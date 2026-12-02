# frozen_string_literal: true

require 'bundler/audit/platform_scanner'

# Ad hoc smoke test used while developing the platform-aware scanner. The
# committed RSpec coverage lives in spec/platform_scanner_spec.rb.
# Run with: ruby -Ilib support/platform_baseline.rb

root = File.expand_path('../spec/bundle/platform_demo', __dir__)
db   = Bundler::Audit::Database.new(
  File.expand_path('../spec/fixtures/platform_advisories', __dir__)
)

linux  = Bundler::Audit::PlatformScanner.new('x86_64-linux',  root, 'Gemfile.lock', db)
darwin = Bundler::Audit::PlatformScanner.new('x86_64-darwin', root, 'Gemfile.lock', db)

linux_results  = linux.scan.to_a
darwin_results = darwin.scan.to_a

raise 'linux result did not converge' unless linux_results.empty?
raise 'darwin result did not converge' unless darwin_results.map(&:to_s) == ['FICTIONAL-LEAF-1']

# The original whole-lockfile scan must still see the vulnerable build even
# though the darwin platform resolution selects the patched one.
require 'bundler/audit/scanner'
whole = Dir.chdir(root) do
          Bundler::Audit::Scanner.new('.', 'Gemfile.lock', db).scan_specs.to_a
        end

raise 'whole-lockfile scan changed' unless
  whole.map(&:to_s) == ['FICTIONAL-LEAF-1']

puts 'BASELINE_PLATFORM linux=clean darwin=FICTIONAL-LEAF-1 whole_lockfile=ok'
