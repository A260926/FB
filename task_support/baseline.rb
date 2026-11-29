require 'uri'

uri = URI.parse('https://example.invalid/catalog?genre=fiction&genre=poetry&edition=')
fields = URI.decode_www_form(uri.query)
raise 'ordered form values' unless fields == [['genre', 'fiction'], ['genre', 'poetry'], ['edition', '']]
raise 'form round-trip' unless URI.encode_www_form(fields) == uri.query
puts 'BASELINE_URI duplicates=2 empty=preserved'
