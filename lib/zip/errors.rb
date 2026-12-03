# frozen_string_literal: true

module Zip
  # The superclass for all rubyzip error types. Simply rescue this one if
  # you don't need to know what sort of error has been raised.
  class Error < StandardError; end

  # Error raised if an unsupported compression method is used.
  class CompressionMethodError < Error
    # The compression method that has caused this error.
    attr_reader :compression_method

    # Create a new CompressionMethodError with the specified incorrect
    # compression method.
    def initialize(method)
      super()
      @compression_method = method
    end

    # The message returned by this error.
    def message
      "Unsupported compression method: #{COMPRESSION_METHODS[@compression_method]}."
    end
  end

  # Error raised if there is a problem while decompressing an archive entry.
  class DecompressionError < Error
    # The error from the underlying Zlib library that caused this error.
    attr_reader :zlib_error

    # Create a new DecompressionError with the specified underlying Zlib
    # error.
    def initialize(zlib_error)
      super()
      @zlib_error = zlib_error
    end

    # The message returned by this error.
    def message
      "Zlib error ('#{@zlib_error.message}') while inflating."
    end
  end

  # Error raised when trying to extract an archive entry over an
  # existing file.
  class DestinationExistsError < Error
    # Create a new DestinationExistsError with the clashing destination.
    def initialize(destination)
      super()
      @destination = destination
    end

    # The message returned by this error.
    def message
      "Cannot create file or directory '#{@destination}'. " \
        'A file already exists with that name.'
    end
  end

  # Error raised when trying to add an entry to an archive where the
  # entry name already exists.
  class EntryExistsError < Error
    # Create a new EntryExistsError with the specified source and name.
    def initialize(source, name)
      super()
      @source = source
      @name = name
    end

    # The message returned by this error.
    def message
      "'#{@source}' failed. Entry #{@name} already exists."
    end
  end

  # Error raised when an entry name is invalid.
  class EntryNameError < Error
    # Create a new EntryNameError with the specified name.
    def initialize(name = nil)
      super()
      @name = name
    end

    # The message returned by this error.
    def message
      if @name.nil?
        'Illegal entry name. Names must have fewer than 65,536 characters.'
      else
        "Illegal entry name '#{@name}'. Names must not start with '/'."
      end
    end
  end

  # Error raised if an entry is larger on extraction than it is advertised
  # to be.
  class EntrySizeError < Error
    # The entry that has caused this error.
    attr_reader :entry

    # Create a new EntrySizeError with the specified entry.
    def initialize(entry)
      super()
      @entry = entry
    end

    # The message returned by this error.
    def message
      "Entry '#{@entry.name}' should be #{@entry.size}B, but is larger when inflated."
    end
  end

  class EntryNumberMismatchError < Error
    # Create a new EntryNumberMismatchError with the specified size and size in bytes.
    def initialize(size, size_in_bytes)
      super()
      @size = size
      @size_in_bytes = size_in_bytes
    end

    # The message returned by this error.
    def message
      "Zip consistency problem: an impossibly high number of entries (#{@size}) " \
        'is declared in this file, compared to the size of the central directory ' \
        "(#{@size_in_bytes} bytes)."
    end
  end

  # Error raised if a split archive is read. Rubyzip does not support reading
  # split archives.
  class SplitArchiveError < Error
    # The message returned by this error.
    def message
      'Rubyzip cannot extract from split archives at this time.'
    end
  end

  # Error raised if there is not enough metadata for the entry to be streamed.
  class StreamingError < Error
    # The entry that has caused this error.
    attr_reader :entry

    # Create a new StreamingError with the specified entry.
    def initialize(entry)
      super()
      @entry = entry
    end

    # The message returned by this error.
    def message
      "The local header of this entry ('#{@entry.name}') does not contain " \
        'the correct metadata for `Zip::InputStream` to be able to ' \
        'uncompress it. Please use `Zip::File` instead of `Zip::InputStream`.'
    end
  end

  # Error raised when the AES authentication code of an entry does not match
  # the contents, i.e. the closing-stage integrity check has failed.
  class IntegrityError < Error; end

  # Error raised when staging an entry would grow the in-memory publication
  # buffer past its configured limit. No partial data is handed over.
  class PublicationMemoryError < Error
    # The configured memory limit in bytes.
    attr_reader :limit

    # The number of plaintext bytes that had been staged when the limit was
    # reached.
    attr_reader :bytesize

    # Create a new PublicationMemoryError.
    def initialize(limit, bytesize)
      @limit = limit
      @bytesize = bytesize
      super()
    end

    # The message returned by this error.
    def message
      "Staging the entry reached #{@bytesize} bytes, which exceeds the " \
        "in-memory publication limit of #{@limit} bytes. No partial data was released."
    end
  end

  # Error raised when the caller-supplied verification callback rejects an
  # entry whose decoding and integrity checks otherwise succeeded.
  class EntryVerificationError < Error
    # The non-nil verdict returned by the verification callback.
    attr_reader :verdict

    # Create a new EntryVerificationError from the callback verdict.
    def initialize(verdict)
      @verdict = verdict
      super("The verification callback rejected the entry: #{verdict}")
    end
  end

  # Error raised when reading from an entry snapshot that has been released.
  class SnapshotReleasedError < Error
    # The name of the entry the snapshot was holding.
    attr_reader :entry_name

    # Create a new SnapshotReleasedError for the named entry.
    def initialize(entry_name)
      @entry_name = entry_name
      super("The released snapshot for entry '#{entry_name}' can no longer be read.")
    end
  end

  # Error raised when an entry publication fails in a way that leaves the
  # underlying archive stream at an unknown position, so iteration cannot
  # safely continue.
  class StreamAbortedError < Error
    # The message returned by this error.
    def message
      'The input stream was aborted by a failed entry publication and can ' \
        'no longer be read. Reopen the archive to continue.'
    end
  end
end
