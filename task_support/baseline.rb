require 'zip'
require 'tempfile'

Tempfile.create(['review', '.zip']) do |fixture|
  Zip::OutputStream.open(fixture.path) do |zip|
    zip.put_next_entry('text/a.txt')
    zip.write('blue')
    zip.put_next_entry('text/b.txt')
    zip.write('green')
  end
  Zip::File.open(fixture.path) do |zip|
    raise 'file payload' unless zip.read('text/b.txt') == 'green'
  end
  Zip::InputStream.open(fixture.path) do |stream|
    first = stream.get_next_entry
    raise 'stream first' unless first.name == 'text/a.txt' && stream.read == 'blue'
    second = stream.get_next_entry
    raise 'stream second' unless second.name == 'text/b.txt' && stream.read == 'green'
    raise 'stream end' unless stream.get_next_entry.nil?
  end
end
class CountingDecrypter < Zip::AESDecrypter
  attr_reader :verified

  def initialize(*args)
    super
    @verified = 0
  end

  def check_integrity!(io)
    super
    @verified += 1
  end
end

Tempfile.create(['verified', '.zip']) do |fixture|
  secret = 'public-demo-phrase'
  strength = Zip::AESEncryption::STRENGTH_256_BIT
  Zip::OutputStream.open(fixture.path, encrypter: Zip::AESEncrypter.new(secret, strength)) do |archive|
    archive.put_next_entry('text/first.txt')
    archive.write('blue')
    archive.put_next_entry('text/second.txt')
    archive.write('green')
  end
  decrypter = CountingDecrypter.new(secret, strength)
  Zip::InputStream.open(fixture.path, decrypter: decrypter) do |stream|
    first = stream.get_next_entry
    raise 'first AES member' unless first.encrypted? && stream.read == 'blue' && decrypter.verified == 1
    second = stream.get_next_entry
    raise 'second AES member' unless second.encrypted? && stream.read == 'green' && decrypter.verified == 2
    raise 'stream end' unless stream.get_next_entry.nil?
  end
end
puts 'BASELINE_RUBYZIP file=green stream=blue,green aes-verified=2'
