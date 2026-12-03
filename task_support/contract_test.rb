# frozen_string_literal: true
#
# Contract test for URI.log_projection.
#
# Run directly:
#
#   ruby -Ilib task_support/contract_test.rb
#
# Prints CONTRACT_OK only when every check passes.  All addresses are
# fictitious and no network request is made.

require 'uri'

CHECKS = []

def check(description)
  yield
  CHECKS << [description, true]
rescue StandardError, ScriptError => e
  CHECKS << [description, false]
  warn "FAIL: #{description}"
  warn "  #{e.class}: #{e.message}"
  raise
end

def assert_equal(expected, actual, message = nil)
  return if expected == actual
  raise "#{message ? message + ': ' : ''}expected #{expected.inspect}, got #{actual.inspect}"
end

def assert(condition, message = 'assertion failed')
  raise message unless condition
end

def assert_raises(klass)
  begin
    yield
  rescue klass => e
    return e
  end
  raise "expected #{klass} to be raised"
end

BASE = 'https://catalog.example.invalid/search'

def address(query = nil)
  query.nil? ? BASE : "#{BASE}?#{query}"
end

def project(query, policy, *args, **options)
  URI.log_projection(URI.parse(address(query)), policy, *args, **options)
end

# ---------------------------------------------------------------------------
# A bibliographic query with repeated fields, an explicitly empty value, and
# an unlisted (sensitive) value.
# ---------------------------------------------------------------------------
check 'duplicate fields keep their order and are projected one by one' do
  query = 'genre=fiction&genre=poetry&edition=&token=alice-session-42'
  policy = { 'genre' => %w[fiction poetry], 'edition' => true }
  result = project(query, policy)

  assert_equal [['genre', 'fiction'], ['genre', 'poetry'],
                ['edition', ''], ['token', URI::LOG_REDACTED_VALUE]],
               result.pairs
  assert_equal 'genre=fiction&genre=poetry&edition=&token=%5BREDACTED%5D',
               result.uri.query
  assert !result.uri.to_s.include?('alice-session-42'),
         'sensitive value leaked into address projection'
end

check 'an empty value is distinct from an absent field' do
  present = project('genre=fiction&edition=', 'genre' => true, 'edition' => true)
  assert_equal [['genre', 'fiction'], ['edition', '']], present.pairs
  assert_equal 'genre=fiction&edition=', present.uri.query

  absent = project('genre=fiction', 'genre' => true, 'edition' => true)
  assert_equal [['genre', 'fiction']], absent.pairs
  assert_equal 'genre=fiction', absent.uri.query
  assert !absent.uri.to_s.include?('edition')
end

check 'an empty form produces no pairs and no fabricated fields' do
  no_query = URI.log_projection(URI.parse(BASE), {})
  assert_equal [], no_query.pairs
  assert_equal BASE, no_query.uri.to_s

  empty_query = URI.log_projection(URI.parse("#{BASE}?"), {})
  assert_equal [], empty_query.pairs
  assert_equal "#{BASE}?", empty_query.uri.to_s
end

# ---------------------------------------------------------------------------
# Explicit character set selected through the existing _charset_ mechanism.
# "書" and "鑑" are valid Windows-31J byte sequences.
# ---------------------------------------------------------------------------
check 'use__charset_ follows decode_www_form and keeps decoded values' do
  query = '_charset_=shift_jis&title=%8F%91&author=%8A%D3&token=reader-key'
  policy = { 'title' => ["書".encode(Encoding::UTF_8)],
             'author' => true }
  result = project(query, policy, use__charset_: true)

  # The decoder switches to Windows-31J for the fields after _charset_.
  assert_equal %w[_charset_ title author token], result.pairs.map { |pair| pair[0] }
  assert_equal "\x8F\x91".b, result.pairs[1][1].b
  assert_equal "\x8A\xD3".b, result.pairs[2][1].b
  assert_equal URI::LOG_REDACTED_VALUE, result.pairs[0][1]
  assert_equal URI::LOG_REDACTED_VALUE, result.pairs[3][1]

  # The projected query uses the existing form encoder, so kept values
  # round-trip as UTF-8 percent escapes.
  decoded = URI.decode_www_form(result.uri.query, Encoding::UTF_8)
  assert_equal [['_charset_', URI::LOG_REDACTED_VALUE],
                ['title', "書"],
                ['author', "鑑"],
                ['token', URI::LOG_REDACTED_VALUE]],
               decoded
  assert !result.uri.to_s.include?('reader-key')
end

# ---------------------------------------------------------------------------
# The same decoded field name encoded in different ways must share one rule.
# ---------------------------------------------------------------------------
check 'equivalent field names with different percent-encodings share a policy' do
  query = '%67enre=fiction&genre=poetry&%E6%9B%B8=book'
  policy = { 'genre' => %w[fiction poetry], "書" => %w[book] }
  result = project(query, policy)

  assert_equal [['genre', 'fiction'], ['genre', 'poetry'], ["書", 'book']],
               result.pairs.map { |name, value| [name.encode(Encoding::UTF_8), value] }
  # A value not listed for the field is redacted even though the field is
  # named in the policy.
  unlisted = project('%67enre=fiction&genre=poetry', 'genre' => %w[fiction])
  assert_equal [['genre', 'fiction'], ['genre', URI::LOG_REDACTED_VALUE]],
               unlisted.pairs
end

check 'policy names in a decoded encoding match decoded field names' do
  # The policy keys are given in UTF-8 while the decoded names are in
  # Windows-31J; both denote the same fields.
  query = '_charset_=shift_jis&%8F%91=novel&%8A%D3=poem'
  policy = { "書" => %w[novel], "鑑" => true }
  result = project(query, policy, use__charset_: true)

  assert_equal "書".encode(Encoding::UTF_8),
               result.pairs[1][0].encode(Encoding::UTF_8)
  assert_equal 'novel', result.pairs[1][1].encode(Encoding::UTF_8)
  assert_equal "鑑".encode(Encoding::UTF_8),
               result.pairs[2][0].encode(Encoding::UTF_8)
  assert_equal 'poem', result.pairs[2][1].encode(Encoding::UTF_8)
end

# ---------------------------------------------------------------------------
# Quotas fail early with an explicit error and never return a partial address.
# ---------------------------------------------------------------------------
check 'a small field quota fails before any projection is returned' do
  error = assert_raises(URI::LogProjectionError) do
    project('genre=fiction&genre=poetry&edition=', { 'genre' => true },
            max_fields: 2)
  end
  assert_equal :too_many_fields, error.reason
  assert !error.message.include?('fiction')
end

check 'a small decoded-text quota fails before any projection is returned' do
  error = assert_raises(URI::LogProjectionError) do
    project('title=encyclopedia', { 'title' => true }, max_decoded_bytes: 4)
  end
  assert_equal :decoded_text_too_large, error.reason
  assert !error.message.include?('encyclopedia')
end

check 'a field name that cannot be classified under the encoding fails' do
  error = assert_raises(URI::LogProjectionError) do
    project('%FF=secret-value', 'ok' => true)
  end
  assert_equal :unclassifiable_field, error.reason
  assert !error.message.include?('secret-value')
end

check 'a policy callback failure does not leak a value or a partial address' do
  error = assert_raises(URI::LogProjectionError) do
    project('genre=fiction&token=secret-value',
            'genre' => ->(_value) { raise 'callback saw a value' },
            'token' => true)
  end
  assert_equal :policy_error, error.reason
  assert !error.message.include?('secret-value')
  assert !error.message.include?('callback saw a value')
end

# ---------------------------------------------------------------------------
# Safety and immutability of the inputs.
# ---------------------------------------------------------------------------
check 'userinfo and fragment never reach the log projection' do
  original = URI.parse(
    'https://librarian:s3cret-pass@catalog.example.invalid:8443/search?genre=fiction#results'
  )
  before = original.to_s
  result = URI.log_projection(original, 'genre' => true)

  assert_equal nil, result.uri.userinfo
  assert_equal nil, result.uri.fragment
  assert_equal 'https://catalog.example.invalid:8443/search?genre=fiction',
               result.uri.to_s
  assert_equal before, original.to_s, 'original URI was modified'
end

check 'the policy and the original URI are not modified' do
  original = URI.parse(address('genre=fiction&token=abc'))
  policy = { 'genre' => %w[fiction], 'token' => false }
  policy_before = policy.dup
  uri_before = original.to_s

  URI.log_projection(original, policy)

  assert_equal uri_before, original.to_s
  assert_equal policy_before, policy
  assert_equal 2, policy.size
end

check 'the returned pairs are ordered and cannot be edited in place' do
  result = project('genre=fiction&token=abc', 'genre' => true)
  assert_equal [['genre', 'fiction'], ['token', URI::LOG_REDACTED_VALUE]],
               result.pairs
  assert result.pairs.frozen?, 'pairs array should be frozen'
  assert result.pairs.all?(&:frozen?), 'pair arrays should be frozen'
end

# ---------------------------------------------------------------------------
# Existing decode options and result shape.
# ---------------------------------------------------------------------------
check 'an explicit encoding is applied like decode_www_form' do
  result = project('title=caf%E9', { 'title' => true }, Encoding::ISO_8859_1)
  assert_equal 1, result.pairs.size
  assert_equal 'café', result.pairs[0][1].encode(Encoding::UTF_8)
  # The emitted query uses the same explicit encoding as decode_www_form.
  assert_equal 'title=caf%E9', result.uri.query
  assert_equal [['title', 'café']],
               URI.decode_www_form(result.uri.query, Encoding::ISO_8859_1).map { |name, value|
                 [name, value.encode(Encoding::UTF_8)]
               }
end

check 'quota boundaries are inclusive and can be disabled' do
  # decodes to "genre"+"fiction" = 5+7 = 12 bytes
  assert_equal [['genre', 'fiction']],
               project('genre=fiction', { 'genre' => true },
                       max_decoded_bytes: 12).pairs
  error = assert_raises(URI::LogProjectionError) do
    project('genre=fiction', { 'genre' => true }, max_decoded_bytes: 11)
  end
  assert_equal :decoded_text_too_large, error.reason
  assert_equal [['genre', 'fiction']],
               project('genre=fiction', { 'genre' => true },
                       max_fields: 1, max_decoded_bytes: nil).pairs
  assert_equal 0, project('', {}, max_fields: 0).pairs.size
end

check 'the result compares equal to its [pairs, uri] tuple' do
  result = project('genre=fiction', 'genre' => true)
  assert_equal [result.pairs, result.uri], result
  assert_equal result, [result.pairs, result.uri]
end

check 'a custom separator keeps decode_www_form semantics' do
  result = project('genre=fiction--genre=poetry--token=abc',
                   { 'genre' => true }, separator: '--')
  assert_equal [['genre', 'fiction'], ['genre', 'poetry'],
                ['token', URI::LOG_REDACTED_VALUE]], result.pairs
end

check 'the result exposes ordered pairs and a loggable URI' do
  result = project('genre=fiction&edition=', 'genre' => true, 'edition' => true)
  pairs, uri = result
  assert_equal result.pairs, pairs
  assert_equal result.uri, uri
  assert_equal result.to_ary, [result.pairs, result.uri]
  assert_equal result.pairs, result[:pairs]
  assert_equal result.uri, result['uri']
  assert_equal({ pairs: result.pairs, uri: result.uri }, result.to_h)
  assert uri.is_a?(URI::Generic)
  assert_equal 'genre=fiction&edition=', uri.query
end

check 'kept values follow the existing form encoding rules' do
  result = project('title=science+fiction&edition=', 'title' => true,
                   'edition' => true)
  assert_equal [['title', 'science fiction'], ['edition', '']], result.pairs
  assert_equal 'title=science+fiction&edition=', result.uri.query
  assert_equal 'title=science+fiction&edition=',
               URI.encode_www_form(result.pairs)
end

if CHECKS.all?(&:last)
  puts 'CONTRACT_OK'
else
  abort 'CONTRACT_FAILED'
end
