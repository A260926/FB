# frozen_string_literal: true

require 'zip/errors'

module Zip
  # EntryPublication groups the objects behind
  # {Zip::InputStream#publish_current_entry}: an in-memory account that bounds
  # the plaintext bytes held on behalf of published entries, the frozen
  # read-only snapshot handed to callers, and the outcome object that reports
  # success or an explicitly classified failure.
  module EntryPublication
    # Finite default upper bound, in bytes, for the plaintext held by live
    # snapshots plus the entry currently being staged. No plaintext is ever
    # spilled to a temporary file.
    DEFAULT_MEMORY_LIMIT = 64 * 1024 * 1024

    # Failure categories whose position inside the archive is known, so the
    # scanner can safely move on to the next member.
    RECOVERABLE_CATEGORIES = {
      PublicationMemoryError => :memory_limit,
      IntegrityError => :integrity,
      DecompressionError => :decompression,
      EntryVerificationError => :verification
    }.freeze

    # Category for a failure raised by the underlying source itself. The
    # source's position is then unknown, so the stream is aborted rather than
    # recovered.
    SOURCE_FAILURE_CATEGORY = :source_read

    # Tracks the plaintext bytes retained by live snapshots. Every successful
    # publication charges the entry's own share against the same limit;
    # releasing a snapshot refunds it.
    class MemoryAccount # :nodoc:
      attr_reader :limit, :used

      def initialize(limit)
        raise Error, 'The publication memory limit must be positive.' unless limit.positive?

        @limit = limit
        @used = 0
      end

      # Verifies that appending `chunk` to a buffer of `staged_bytesize`
      # bytes stays within the limit. Raises before any bytes are appended,
      # so an over-limit entry never delivers partial data.
      def charge!(staged_bytesize, chunk_bytesize)
        projected = @used + staged_bytesize + chunk_bytesize
        return if projected <= @limit

        raise PublicationMemoryError.new(@limit, projected)
      end

      def retain(bytesize)
        @used += bytesize
      end

      def release(bytesize)
        @used -= bytesize
      end
    end

    # A frozen, segmentable, read-only view of one published entry's
    # plaintext. The snapshot owns its own copy of the bytes, so it stays
    # readable after the originating InputStream advances to another member,
    # rewinds the current member, or is closed.
    class Snapshot
      include Enumerable

      # The name of the entry this snapshot was published from.
      attr_reader :entry_name

      # The number of plaintext bytes held by the snapshot.
      attr_reader :size

      alias bytesize size
      alias length size

      def initialize(entry_name, content, account) # :nodoc:
        @entry_name = entry_name
        @content = content.freeze
        @size = content.bytesize
        @read_position = 0
        @released = false
        @account = account
        @account.retain(@size)
      end

      # Reads up to `length` bytes from the snapshot, advancing its read
      # position. With no argument, reads all remaining bytes. Behaves like
      # IO#read at end-of-data (an empty string for a length-less read, nil
      # when a positive length was requested).
      def read(length = nil, out_string = nil)
        ensure_readable!
        raise ArgumentError, 'negative string size' if length&.negative?

        if eof?
          result = length.nil? || length.zero? ? +''.b : nil
        else
          amount = length.nil? ? @content.bytesize - @read_position : length
          result = @content.byteslice(@read_position, amount)
          @read_position += result.bytesize
        end

        return result if out_string.nil?

        encoding = out_string.encoding
        out_string.replace(result || +''.b).force_encoding(encoding)
        # Match IO#read: a positive-length read at EOF returns nil even when
        # an output buffer was supplied.
        result.nil? ? nil : out_string
      end

      # Resets the segment read position to the start of the snapshot.
      def rewind
        ensure_readable!
        @read_position = 0
        0
      end

      # Yields the held bytes in non-overlapping segments of `length` bytes.
      def each(length = 4096)
        return to_enum(:each, length) unless block_given?

        ensure_readable!
        raise ArgumentError, 'invalid segment size' unless length.positive?

        offset = 0
        while offset < @content.bytesize
          yield @content.byteslice(offset, length)
          offset += length
        end
        self
      end

      # Yields every held byte as a single-character string.
      def each_byte
        return to_enum(:each_byte) unless block_given?

        ensure_readable!
        @content.each_byte { |byte| yield byte }
        self
      end

      # Segment access without moving the read position.
      def slice(*args)
        ensure_readable!
        @content.slice(*args)
      end

      alias [] slice

      # The current segment read position.
      def pos
        ensure_readable!
        @read_position
      end

      def eof?
        ensure_readable!
        @read_position >= @content.bytesize
      end

      def empty?
        ensure_readable!
        @content.empty?
      end

      # The frozen plaintext held by the snapshot.
      def string
        ensure_readable!
        @content
      end

      alias to_s string

      # True once {#release} has been called.
      def released?
        @released
      end

      alias closed? released?

      # Frees the held plaintext and refunds its memory share. Idempotent:
      # returns true when this call performed the release, false afterwards.
      # Any later read raises {Zip::SnapshotReleasedError}.
      def release
        return false if @released

        @released = true
        @content = nil
        @read_position = nil
        @account.release(@size)
        true
      end

      private

      def ensure_readable!
        raise SnapshotReleasedError, @entry_name if @released
      end
    end

    # The result of {Zip::InputStream#publish_current_entry}. A failed
    # outcome never carries entry contents: it only reports a status, the
    # original error category and the originating exception.
    class Outcome
      # :published means a snapshot is available; :recoverable means the
      # member failed but the next member can be entered safely; :aborted
      # means the underlying stream can no longer be used and must be
      # reopened.
      STATUSES = %i[published recoverable aborted].freeze

      attr_reader :status, :error_category, :error, :snapshot, :entry_name

      def self.published(snapshot, entry_name) # :nodoc:
        new(:published, nil, nil, snapshot, entry_name)
      end

      def self.failure(status, error_category, error, entry_name) # :nodoc:
        new(status, error_category, error, nil, entry_name)
      end

      def initialize(status, error_category, error, snapshot, entry_name) # :nodoc:
        @status = status
        @error_category = error_category
        @error = error
        @snapshot = snapshot
        @entry_name = entry_name
      end

      def published?
        @status == :published
      end

      def recoverable?
        @status == :recoverable
      end

      def aborted?
        @status == :aborted
      end
    end
  end
end
