# frozen_string_literal: true

# Contract test for the per-member publication entry point on
# Zip::InputStream. A scanner module may only analyse the text of an AES
# member whose integrity has been confirmed; publish_current_entry stages a
# selected member through the library's own AES decryption, decompression
# and integrity checks and only releases a frozen read-only view when every
# stage succeeds.
#
# Run with: ruby -Ilib task_support/contract_test.rb
# On full success this prints CONTRACT_OK as its last line.

require 'zip'
require 'stringio'

PASSWORD = 'public-demo-phrase'
STRENGTH = Zip::AESEncryption::STRENGTH_256_BIT
TEXT1 = ('blue-river' * 5_000).b # 50_000 bytes, spans several stage chunks
TEXT2 = 'green-valley'.b
ENTRY1 = 'text/first.txt'
ENTRY2 = 'text/second.txt'

def check(label)
  raise "contract check failed: #{label}" unless yield
end

def build_aes_archive
  Zip::OutputStream.write_buffer(
    encrypter: Zip::AESEncrypter.new(PASSWORD, STRENGTH)
  ) do |archive|
    archive.put_next_entry(ENTRY1)
    archive.write(TEXT1)
    archive.put_next_entry(ENTRY2)
    archive.write(TEXT2)
  end
end

def fresh_decrypter
  Zip::AESDecrypter.new(PASSWORD, STRENGTH)
end

# Counts the real closing-stage integrity checks, so the success path proves
# the genuine AES pipeline ran rather than a byte-counting shortcut.
class CountingAESDecrypter < Zip::AESDecrypter
  attr_reader :integrity_checks

  def initialize(*)
    super
    @integrity_checks = 0
  end

  def check_integrity!(io)
    super
    @integrity_checks += 1
  end
end

# Test double for a closing-stage failure: decryption and inflation run, but
# the authentication-code verification rejects the member.
class IntegrityFaultDecrypter < Zip::AESDecrypter
  def check_integrity!(_io)
    raise Zip::IntegrityError, 'Integrity fault'
  end
end

# A project-specific subclass of the library's integrity error must still be
# classified by category rather than aborting the stream.
class CustomIntegrityError < Zip::IntegrityError; end

class CustomIntegrityFaultDecrypter < Zip::AESDecrypter
  def check_integrity!(_io)
    raise CustomIntegrityError, 'project-specific integrity failure'
  end
end

# Test double for a source that dies while an entry's payload is being read.
class InterruptingIO < StringIO
  def initialize(content, fail_from_offset)
    super(content)
    @fail_from_offset = fail_from_offset
  end

  def read(length, *rest)
    raise IOError, 'source interrupted while reading member payload' if tell >= @fail_from_offset

    super
  end
end

# ---------------------------------------------------------------------------
# 1. Happy path on a real AES archive: real decode, real integrity check,
#    publication of both members, and per-member memory accounting.
# ---------------------------------------------------------------------------
archive = build_aes_archive
archive.rewind
decrypter = CountingAESDecrypter.new(PASSWORD, STRENGTH)

Zip::InputStream.open(archive, decrypter: decrypter) do |stream|
  entry1 = stream.get_next_entry
  check('first member is AES') { entry1.aes? && entry1.encrypted? }

  outcome1 = stream.publish_current_entry
  check('first outcome published') { outcome1.published? && outcome1.entry_name == ENTRY1 }
  snapshot1 = outcome1.snapshot
  check('first content is the full plaintext, not a byte count guess') do
    snapshot1.string == TEXT1 && snapshot1.size == TEXT1.bytesize
  end
  check('view is frozen and held in memory') do
    snapshot1.string.frozen? && snapshot1.string.is_a?(String)
  end
  check('one real integrity check per published member') { decrypter.integrity_checks == 1 }
  check('first member charged its own share') do
    stream.publication_memory_used == TEXT1.bytesize
  end

  # Segmentable, position-tracking, read-only access.
  check('segmented reads join back to the plaintext') do
    snapshot1.rewind
    joined = +''.b
    snapshot1.each(4096) { |segment| joined << segment }
    joined == TEXT1
  end
  check('bounded read advances the segment position') do
    snapshot1.rewind
    snapshot1.read(10) == TEXT1.byteslice(0, 10) && snapshot1.pos == 10
  end
  check('length read at eof returns nil, bare read returns empty string') do
    snapshot1.read(TEXT1.bytesize).nil? == false &&
      snapshot1.read(8).nil? &&
      snapshot1.read == '' &&
      snapshot1.eof?
  end
  check('slicing does not move the read position') do
    snapshot1.rewind
    snapshot1[0, 4] == TEXT1.byteslice(0, 4) && snapshot1.pos.zero?
  end

  # Advancing the InputStream must not invalidate the frozen view.
  entry2 = stream.get_next_entry
  check('advanced to the second member while the first view stays valid') do
    entry2.name == ENTRY2 && snapshot1.string == TEXT1
  end

  outcome2 = stream.publish_current_entry
  check('second outcome published') { outcome2.published? && outcome2.entry_name == ENTRY2 }
  snapshot2 = outcome2.snapshot
  check('second content decoded and verified') { snapshot2.string == TEXT2 }
  check('two real integrity checks after two publications') { decrypter.integrity_checks == 2 }
  check('both members deduct their own shares') do
    stream.publication_memory_used == TEXT1.bytesize + TEXT2.bytesize
  end

  check('archive is exhausted') { stream.get_next_entry.nil? }

  check('releasing the first view refunds only its share') do
    snapshot1.release == true &&
      stream.publication_memory_used == TEXT2.bytesize &&
      snapshot1.released?
  end
  check('release is idempotent') { snapshot1.release == false }
  read_after_release =
    begin
      snapshot1.read
      :no_error
    rescue Zip::SnapshotReleasedError => e
      e.entry_name == ENTRY1 ? :released_error : :wrong_entry
    end
  check('reading a released view gives an explicit error') { read_after_release == :released_error }
  check('the other view stays readable') { snapshot2.string == TEXT2 }

  snapshot2.release
  check('releasing every view returns all memory') { stream.publication_memory_used.zero? }
end

# ---------------------------------------------------------------------------
# 2. The view outlives a rewind of the current member and stream close.
# ---------------------------------------------------------------------------
archive = build_aes_archive
archive.rewind
stream = Zip::InputStream.new(archive, decrypter: fresh_decrypter)
stream.get_next_entry
frozen_view = stream.publish_current_entry.snapshot

stream.rewind
republished = stream.publish_current_entry.snapshot
check('rewind republishes identical but independent content') do
  republished.string == TEXT1 &&
    republished.string.object_id != frozen_view.string.object_id &&
    frozen_view.string == TEXT1
end

stream.close
check('view stays readable after the stream is closed') do
  frozen_view.read(5) == TEXT1.byteslice(0, 5) && republished.string == TEXT1
end
frozen_view.release
republished.release

# ---------------------------------------------------------------------------
# 3. Closing-stage integrity failure (test double): recoverable, no payload.
# ---------------------------------------------------------------------------
archive = build_aes_archive
archive.rewind
Zip::InputStream.open(archive, decrypter: IntegrityFaultDecrypter.new(PASSWORD, STRENGTH)) do |stream|
  stream.get_next_entry
  outcome = stream.publish_current_entry
  check('integrity fault is recoverable') { outcome.recoverable? && !stream.aborted? }
  check('integrity category and original error are retained') do
    outcome.error_category == :integrity &&
      outcome.error.is_a?(Zip::IntegrityError) &&
      outcome.entry_name == ENTRY1
  end
  check('failed publication carries no body and charges no memory') do
    outcome.snapshot.nil? && stream.publication_memory_used.zero?
  end

  next_entry = stream.get_next_entry
  check('scanner may safely enter the next member') { next_entry.name == ENTRY2 }
  second = stream.publish_current_entry
  check('the next member fails the same closing check, still recoverably') do
    second.recoverable? && second.error_category == :integrity && second.snapshot.nil?
  end
  check('the stream can still reach its end') { stream.get_next_entry.nil? }
end

# A subclass of a data-layer error keeps the same recoverable classification.
archive = build_aes_archive
archive.rewind
Zip::InputStream.open(
  archive, decrypter: CustomIntegrityFaultDecrypter.new(PASSWORD, STRENGTH)
) do |stream|
  stream.get_next_entry
  outcome = stream.publish_current_entry
  check('a custom integrity subclass is still recoverable') do
    outcome.recoverable? &&
      outcome.error_category == :integrity &&
      outcome.error.is_a?(CustomIntegrityError) &&
      !stream.aborted?
  end
  check('the next member remains reachable after a custom error') do
    stream.get_next_entry.name == ENTRY2
  end
end

# ---------------------------------------------------------------------------
# 4. A genuinely corrupted archive is rejected by the real AES check.
# ---------------------------------------------------------------------------
original = build_aes_archive.string
corrupted = original.dup
metadata_io = StringIO.new(original)
metadata_file = Zip::File.open_buffer(metadata_io)
first = metadata_file.entries.first
payload_start = first.local_header_offset +
                first.calculate_local_header_size +
                fresh_decrypter.header_bytesize
metadata_file.close
corrupted.setbyte(payload_start + 5, corrupted.getbyte(payload_start + 5) ^ 0xFF)

Zip::InputStream.open(StringIO.new(corrupted), decrypter: fresh_decrypter) do |stream|
  stream.get_next_entry
  outcome = stream.publish_current_entry
  check('real corruption is a recoverable data-layer failure with no body') do
    outcome.recoverable? &&
      [:integrity, :decompression].include?(outcome.error_category) &&
      outcome.snapshot.nil? &&
      !stream.aborted?
  end
  check('the following member is still reachable') { stream.get_next_entry.name == ENTRY2 }
end

# ---------------------------------------------------------------------------
# 5. Source read interruption (test double): the stream cannot continue.
# ---------------------------------------------------------------------------
failing_source = InterruptingIO.new(build_aes_archive.string, payload_start)
Zip::InputStream.open(failing_source, decrypter: fresh_decrypter) do |stream|
  stream.get_next_entry
  outcome = stream.publish_current_entry
  check('source interruption aborts the stream') do
    outcome.aborted? && stream.aborted? &&
      outcome.error_category == :source_read &&
      outcome.error.is_a?(IOError) &&
      outcome.snapshot.nil?
  end

  aborted_errors = []
  begin
    stream.get_next_entry
  rescue Zip::StreamAbortedError
    aborted_errors << :next_entry
  end
  begin
    stream.rewind
  rescue Zip::StreamAbortedError
    aborted_errors << :rewind
  end
  begin
    stream.publish_current_entry
  rescue Zip::StreamAbortedError
    aborted_errors << :publish
  end
  check('every further read on the aborted stream is refused') do
    aborted_errors == %i[next_entry rewind publish]
  end
end

# Reopening the archive recovers: the same bytes are fully publishable again.
Zip::InputStream.open(StringIO.new(original), decrypter: fresh_decrypter) do |stream|
  stream.get_next_entry
  check('reopened stream publishes the first member') do
    stream.publish_current_entry.snapshot.string == TEXT1
  end
  stream.get_next_entry
  check('reopened stream publishes the second member') do
    stream.publish_current_entry.snapshot.string == TEXT2
  end
end

# ---------------------------------------------------------------------------
# 6. Finite memory cap: over-limit members deliver nothing, smaller ones pass.
# ---------------------------------------------------------------------------
archive = build_aes_archive
archive.rewind
Zip::InputStream.open(
  archive,
  decrypter: fresh_decrypter,
  publication_memory_limit: 4096
) do |stream|
  check('configured limit is exposed') { stream.publication_memory_limit == 4096 }

  stream.get_next_entry
  outcome = stream.publish_current_entry
  check('oversized member is a recoverable memory failure') do
    outcome.recoverable? &&
      outcome.error_category == :memory_limit &&
      outcome.error.is_a?(Zip::PublicationMemoryError) &&
      outcome.error.limit == 4096 &&
      outcome.error.bytesize > 4096 &&
      outcome.snapshot.nil?
  end
  check('no partial bytes are retained') { stream.publication_memory_used.zero? }

  stream.get_next_entry
  small = stream.publish_current_entry
  check('a member that fits is still published and charged') do
    small.published? &&
      small.snapshot.string == TEXT2 &&
      stream.publication_memory_used == TEXT2.bytesize
  end
  small.snapshot.release
end

# ---------------------------------------------------------------------------
# 7. Verification callback: a verdict rejects, nil accepts, no body on reject.
# ---------------------------------------------------------------------------
archive = build_aes_archive
archive.rewind
policy = ->(plaintext) { plaintext.include?('blue') ? 'blue members are quarantined' : nil }

Zip::InputStream.open(archive, decrypter: fresh_decrypter) do |stream|
  stream.get_next_entry
  rejected = stream.publish_current_entry(verification: policy)
  check('callback verdict rejects with the verification category') do
    rejected.recoverable? &&
      rejected.error_category == :verification &&
      rejected.error.is_a?(Zip::EntryVerificationError) &&
      rejected.error.verdict == 'blue members are quarantined' &&
      rejected.snapshot.nil?
  end

  stream.get_next_entry
  accepted = stream.publish_current_entry(verification: policy)
  check('a nil verdict publishes the member') do
    accepted.published? && accepted.snapshot.string == TEXT2
  end
  accepted.snapshot.release
end

# ---------------------------------------------------------------------------
# 8. Usage guard: publishing without selecting a member is a usage error.
# ---------------------------------------------------------------------------
Zip::InputStream.open(StringIO.new(original), decrypter: fresh_decrypter) do |stream|
  begin
    stream.publish_current_entry
    check('publishing without a current member must raise') { false }
  rescue Zip::Error => e
    check('usage error is explicit and does not abort the stream') do
      e.message.include?('no current entry') && !stream.aborted?
    end
  end
  check('the stream is still usable after the usage error') do
    stream.get_next_entry.name == ENTRY1
  end
end

puts 'CONTRACT_OK'
