# frozen_string_literal: true

require 'zip/entry_publication'

##
module Zip
  # InputStream is the basic class for reading zip entries in a
  # zip file. It is possible to create a InputStream object directly,
  # passing the zip file name to the constructor, but more often than not
  # the InputStream will be obtained from a File (perhaps using the
  # ZipFileSystem interface) object for a particular entry in the zip
  # archive.
  #
  # A InputStream inherits IOExtras::AbstractInputStream in order
  # to provide an IO-like interface for reading from a single zip
  # entry. Beyond methods for mimicking an IO-object it contains
  # the method get_next_entry for iterating through the entries of
  # an archive. get_next_entry returns a Entry object that describes
  # the zip entry the InputStream is currently reading from.
  #
  # Example that creates a zip archive with ZipOutputStream and reads it
  # back again with a InputStream.
  #
  #   require 'zip'
  #
  #   Zip::OutputStream.open("my.zip") do |io|
  #
  #     io.put_next_entry("first_entry.txt")
  #     io.write "Hello world!"
  #
  #     io.put_next_entry("adir/first_entry.txt")
  #     io.write "Hello again!"
  #   end
  #
  #
  #   Zip::InputStream.open("my.zip") do |io|
  #
  #     while (entry = io.get_next_entry)
  #       puts "Contents of #{entry.name}: '#{io.read}'"
  #     end
  #   end
  #
  # java.util.zip.ZipInputStream is the original inspiration for this
  # class.
  class InputStream
    CHUNK_SIZE = 32_768 # :nodoc:
    PUBLICATION_CHUNK_SIZE = 16_384 # :nodoc:

    include ::Zip::IOExtras::AbstractInputStream

    # Opens the indicated zip file. An exception is thrown
    # if the specified offset in the specified filename is
    # not a local zip entry header.
    #
    # @param context [String||IO||StringIO] file path or IO/StringIO object
    # @param offset [Integer] offset in the IO/StringIO
    # @param publication_memory_limit [Integer] upper bound, in bytes, for the
    #   plaintext held by published entry snapshots plus the entry being
    #   staged. Defaults to {Zip::EntryPublication::DEFAULT_MEMORY_LIMIT}.
    # This method also accepts the standard IO encoding options:
    # `external_encoding:`, `internal_encoding:` and `encoding:`.
    def initialize(
      context,
      offset: 0,
      decrypter: nil,
      publication_memory_limit: EntryPublication::DEFAULT_MEMORY_LIMIT,
      **opts
    )
      super(**opts)
      @archive_io = get_io(context, offset)
      @decompressor = ::Zip::NullDecompressor
      @decrypter = decrypter
      @current_entry = nil
      @complete_entry = nil
      @publication_account = EntryPublication::MemoryAccount.new(publication_memory_limit)
      @aborted = false
    end

    # Close this InputStream. All further IO will raise an IOError.
    def close
      @archive_io.close
    end

    # True after a publication failure has left the underlying source
    # unusable. The archive must be reopened before another member can be
    # read.
    def aborted?
      @aborted
    end

    # The configured upper bound, in bytes, on plaintext held by live
    # snapshots plus the member being staged.
    def publication_memory_limit
      @publication_account.limit
    end

    # The plaintext bytes currently charged to live snapshots. Each
    # successful publication adds its member's share; releasing a snapshot
    # refunds it.
    def publication_memory_used
      @publication_account.used
    end

    # Returns an Entry object and positions the stream at the beginning of
    # the entry data. It is necessary to call this method on a newly created
    # InputStream before reading from the first entry in the archive.
    # Returns nil when there are no more entries.
    def get_next_entry
      ensure_not_aborted!

      unless @current_entry.nil?
        raise StreamingError, @current_entry if @current_entry.incomplete?

        @archive_io.seek(@current_entry.next_header_offset, IO::SEEK_SET)
      end

      open_entry
    end

    # Rewinds the stream to the beginning of the current entry.
    def rewind
      ensure_not_aborted!
      return if @current_entry.nil?

      @lineno = 0
      @pos    = 0
      @archive_io.seek(@current_entry.local_header_offset, IO::SEEK_SET)
      open_entry
    end

    # Modelled after IO#sysread.
    #
    # Reads up to maxlen bytes from the stream; returns a string
    # (either a new string or the given out_string).
    # Its encoding is the unchanged encoding of out_string, if out_string is
    # given; ASCII-8BIT, otherwise. Output contains maxlen bytes from the
    # stream, if available; otherwise contains all available bytes, if any
    # available; otherwise is an empty string.
    #
    # This method should not be used with buffered input stream-reader methods,
    # such as #read, #readline, #gets.
    def sysread(maxlen = nil, out_string = nil)
      # Remove the default value for maxlen for version 4.
      return (maxlen.nil? || maxlen.zero? ? '' : nil) if eof?

      output = produce_input(maxlen)

      if out_string.nil?
        output.force_encoding(@internal_encoding || @external_encoding)
      else
        encoding = out_string.encoding
        out_string.replace(output).force_encoding(encoding)
      end
    end

    # Returns the size of the current entry, or `nil` if there isn't one.
    def size
      return if @current_entry.nil?

      @current_entry.size
    end

    # Stages the current member through the library's own AES decryption,
    # decompression and integrity checks and, only if every stage succeeds,
    # publishes a frozen, segmentable, read-only {Zip::EntryPublication::Snapshot}.
    #
    # Completion is determined by the member's end-of-data and the closing
    # integrity check, never by counting already-read bytes. A failure never
    # delivers partial content: the result is an
    # {Zip::EntryPublication::Outcome} whose `status` is either `:recoverable`
    # (the scanner may safely move to the next member) or `:aborted` (the
    # source is unusable and the archive must be reopened), carrying the
    # original error category but no payload.
    #
    # @param verification [Proc, nil] optional callback invoked with the
    #   staged plaintext after integrity has been confirmed. Returning a
    #   non-nil verdict rejects the entry with an `:verification` category.
    # @return [Zip::EntryPublication::Outcome]
    def publish_current_entry(verification: nil)
      ensure_not_aborted!

      # Validated before the guarded pipeline so a usage error propagates
      # instead of being reported as an aborted archive.
      entry = require_current_entry!
      buffer = +''.b

      begin
        # Drive the real pipeline (decrypt -> inflate -> AES integrity
        # check) to its true end, charging the shared memory budget before
        # each chunk is retained, so an over-limit member never hands over
        # partial data. Completion comes from the decompressor's own
        # end-of-data (and the closing integrity check it triggers), not
        # from the number of bytes staged.
        until @decompressor.eof?
          chunk = @decompressor.read(PUBLICATION_CHUNK_SIZE)
          next if chunk.nil? || chunk.empty?

          @publication_account.charge!(buffer.bytesize, chunk.bytesize)
          buffer << chunk
        end

        run_verification!(verification, buffer)

        snapshot = EntryPublication::Snapshot.new(entry.name, buffer, @publication_account)
        EntryPublication::Outcome.published(snapshot, entry.name)
      rescue StandardError => e
        classify_publication_failure(e, entry.name)
      end
    end

    class << self
      # Same as #initialize but if a block is passed the opened
      # stream is passed to the block and closed when the block
      # returns.
      def open(
        filename_or_io,
        offset: 0,
        decrypter: nil,
        publication_memory_limit: EntryPublication::DEFAULT_MEMORY_LIMIT,
        **opts
      )
        zio = new(
          filename_or_io,
          offset: offset,
          decrypter: decrypter,
          publication_memory_limit: publication_memory_limit,
          **opts
        )
        return zio unless block_given?

        begin
          yield zio
        ensure
          zio.close if zio
        end
      end
    end

    protected

    def get_io(io_or_file, offset = 0) # :nodoc:
      if io_or_file.respond_to?(:seek)
        io = io_or_file.dup
        io.seek(offset, ::IO::SEEK_SET)
        io
      else
        file = ::File.open(io_or_file, 'rb')
        file.seek(offset, ::IO::SEEK_SET)
        file
      end
    end

    def open_entry # :nodoc:
      @current_entry = ::Zip::Entry.read_local_entry(@archive_io)
      return if @current_entry.nil?

      if @current_entry.incomplete? && @current_entry.compressed_size == 0 && !@complete_entry
        raise StreamingError, @current_entry
      end

      @decompressor = assemble_io
      flush
      @current_entry
    end

    def assemble_io # :nodoc:
      io = if @current_entry.encrypted?
             raise Error, 'A password is required to decode this zip file.' if @decrypter.nil?

             get_decrypted_io
           else
             @archive_io
           end

      get_decompressor(io)
    end

    def get_decrypted_io # :nodoc:
      header = @archive_io.read(@decrypter.header_bytesize)
      @decrypter.reset!(header)

      compressed_size =
        if @current_entry.incomplete? && @current_entry.crc == 0 &&
           @current_entry.compressed_size == 0 && @complete_entry
          @complete_entry.compressed_size
        else
          @current_entry.compressed_size
        end

      if @decrypter.kind_of?(::Zip::AESDecrypter)
        compressed_size -= @decrypter.header_bytesize
        compressed_size -= ::Zip::AESEncryption::AUTHENTICATION_CODE_LENGTH
      end

      ::Zip::DecryptedIo.new(@archive_io, @decrypter, compressed_size)
    end

    def get_decompressor(io) # :nodoc:
      return ::Zip::NullDecompressor if @current_entry.nil?

      decompressed_size =
        if @current_entry.incomplete? && @current_entry.crc == 0 &&
           @current_entry.size == 0 && @complete_entry
          @complete_entry.size
        else
          @current_entry.size
        end

      decompressor_class = ::Zip::Decompressor.find_by_compression_method(
        @current_entry.compression_method
      )
      if decompressor_class.nil?
        raise ::Zip::CompressionMethodError, @current_entry.compression_method
      end

      decompressor_class.new(io, decompressed_size)
    end

    def produce_input(maxlen = CHUNK_SIZE) # :nodoc:
      @decompressor.read(maxlen)
    end

    def input_finished? # :nodoc:
      @decompressor.eof?
    end

    private

    def require_current_entry!
      if @current_entry.nil?
        raise Error, 'There is no current entry to publish. Call #get_next_entry first.'
      end

      @current_entry
    end

    def ensure_not_aborted!
      raise StreamAbortedError if @aborted
    end

    def run_verification!(verification, buffer)
      return if verification.nil?

      verdict = verification.call(buffer)
      raise EntryVerificationError, verdict unless verdict.nil?
    end

    # Decides whether a failed publication leaves the archive in a usable
    # position. Failures in the data layer (memory cap, integrity, inflation,
    # the verification verdict) leave the source IO intact and seekable, so
    # the next member can still be located. A failure raised by the source
    # itself means its position is unknown, so the stream is aborted.
    def classify_publication_failure(error, entry_name)
      # Match by ancestry so a subclass of the library's data-layer errors is
      # still recognised as recoverable rather than aborting the stream.
      match = EntryPublication::RECOVERABLE_CATEGORIES.find do |error_class, _category|
        error.is_a?(error_class)
      end

      if match
        EntryPublication::Outcome.failure(:recoverable, match.last, error, entry_name)
      else
        @aborted = true
        EntryPublication::Outcome.failure(
          :aborted, EntryPublication::SOURCE_FAILURE_CATEGORY, error, entry_name
        )
      end
    end
  end
end

# Copyright (C) 2002, 2003 Thomas Sondergaard
# rubyzip is free software; you can redistribute it and/or
# modify it under the terms of the ruby license.
