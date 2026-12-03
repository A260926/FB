#!/usr/bin/env ruby
#
# Tests for Bundler::Audit::PlatformScanner.
#
# Run with:
#
#   ruby -Ilib test/platform_scanner_test.rb
#
# These tests only use the fictional gems locked in test/fixtures and the
# local test advisories in test/fixtures/advisories. They never run
# `bundle install` and never query the remote ruby-advisory-db.
#

# bundler's LockfileParser resolves Bundler.root while parsing; point it at
# the fixture bundle so the tests do not depend on the caller's cwd.
ENV['BUNDLE_GEMFILE'] ||= File.expand_path('fixtures/platform_bundle/Gemfile',__dir__)

$LOAD_PATH.unshift(File.expand_path('../lib',__dir__))

require 'minitest/autorun'

require 'bundler/audit/scanner'
require 'bundler/audit/platform_scanner'

class PlatformScannerTest < Minitest::Test

  FIXTURES    = File.expand_path('fixtures',__dir__)
  ADVISORY_DB = File.join(FIXTURES,'advisories')

  LINUX  = 'x86_64-linux'
  DARWIN = 'arm64-darwin-22'
  RUBY   = 'ruby'

  #
  # The fixture lockfile contains two deployment platforms plus the generic
  # fallback platform:
  #
  #   PLATFORMS
  #     ruby                <- the fallback platform (generic builds)
  #     arm64-darwin-22     <- deployment platform without specific builds
  #     x86_64-linux        <- deployment platform with specific builds
  #
  # acme-web is locked twice: a generic build pulling acme-net ~> 1.0, and
  # an x86_64-linux build pulling acme-net ~> 2.0 plus acme-ffi. acme-net is
  # also locked twice (1.2.0 generic, 2.0.0 x86_64-linux). Only acme-net
  # 2.0.0 is affected by the fictional CVE-2099-0001, so the conclusion of
  # the audit depends on which build the platform selects.
  #

  def database
    Bundler::Audit::Database.new(ADVISORY_DB)
  end

  def scanner(bundle='platform_bundle')
    Bundler::Audit::PlatformScanner.new(File.join(FIXTURES,bundle),'Gemfile.lock',database)
  end

  def unpatched_summary(report)
    report.unpatched_gems.map do |result|
      [
        result.gem.name,
        result.gem.version.to_s,
        result.gem.platform.to_s,
        result.advisory.id,
        result.path.map(&:to_s)
      ]
    end
  end

  def unresolved_summary(report)
    report.unresolved_dependencies.map do |result|
      [result.reason, result.path.map(&:to_s)]
    end
  end

  def test_initialize_requires_an_existing_lockfile
    assert_raises(Bundler::GemfileLockNotFound) do
      scanner('no_such_bundle')
    end
  end

  def test_scan_without_a_block_returns_an_enumerator
    assert_kind_of Enumerator, scanner.scan(LINUX)
  end

  def test_linux_report_selects_the_platform_builds
    report = scanner.report(LINUX)

    assert_equal 'x86_64-linux', report.platform.to_s
    assert report.vulnerable?
    refute report.unresolved?

    assert_equal(
      [
        ['acme-log',    '1.1.0', 'ruby',         'CVE-2099-0002', ['acme-json (>= 0)', 'acme-log (>= 1.0)']],
        ['acme-net',    '2.0.0', 'x86_64-linux', 'CVE-2099-0001', ['acme-web (~> 1.0)', 'acme-net (~> 2.0)']],
        ['acme-shared', '1.3.0', 'ruby',         'CVE-2099-0003', ['acme-left (>= 0)', 'acme-shared (>= 1.0)']]
      ],
      unpatched_summary(report)
    )

    # the linux build of acme-web was selected over the generic build, and
    # it pulled the linux build of acme-net plus the linux-only acme-ffi.
    assert_equal(
      %w[
        acme-cycle-a-1.0.0
        acme-cycle-b-1.0.0
        acme-ffi-1.4.0-x86_64-linux
        acme-json-2.0.0
        acme-left-1.0.0
        acme-log-1.1.0
        acme-net-2.0.0-x86_64-linux
        acme-right-1.0.0
        acme-shared-1.3.0
        acme-web-1.0.0-x86_64-linux
      ],
      report.resolved_specs.map(&:full_name)
    )
  end

  def test_darwin_report_falls_back_to_the_generic_builds
    report = scanner.report(DARWIN)

    assert report.vulnerable?
    refute report.unresolved?

    # no CVE-2099-0001: the generic acme-web build pulls acme-net ~> 1.0,
    # which resolves to the unaffected 1.2.0.
    assert_equal(
      [
        ['acme-log',    '1.1.0', 'ruby', 'CVE-2099-0002', ['acme-json (>= 0)', 'acme-log (>= 1.0)']],
        ['acme-shared', '1.3.0', 'ruby', 'CVE-2099-0003', ['acme-left (>= 0)', 'acme-shared (>= 1.0)']]
      ],
      unpatched_summary(report)
    )

    # the linux-only acme-ffi is never resolved on darwin.
    assert_equal(
      %w[
        acme-cycle-a-1.0.0
        acme-cycle-b-1.0.0
        acme-json-2.0.0
        acme-left-1.0.0
        acme-log-1.1.0
        acme-net-1.2.0
        acme-right-1.0.0
        acme-shared-1.3.0
        acme-web-1.0.0
      ],
      report.resolved_specs.map(&:full_name)
    )
  end

  def test_changing_only_the_platform_changes_the_conclusion
    linux_report  = scanner.report(LINUX)
    darwin_report = scanner.report(DARWIN)

    linux_advisories  = linux_report.unpatched_gems.map { |result| result.advisory.id }
    darwin_advisories = darwin_report.unpatched_gems.map { |result| result.advisory.id }

    # the exact same lockfile and the exact same advisory database produce
    # different conclusions for the two deployment platforms.
    assert_includes linux_advisories,  'CVE-2099-0001'
    refute_includes darwin_advisories, 'CVE-2099-0001'

    # ... because the platform decides which locked build of acme-web (and
    # therefore which locked version of acme-net) would be installed.
    linux_acme_net  = linux_report.resolved_specs.find  { |spec| spec.name == 'acme-net' }
    darwin_acme_net = darwin_report.resolved_specs.find { |spec| spec.name == 'acme-net' }

    assert_equal '2.0.0',         linux_acme_net.version.to_s
    assert_equal 'x86_64-linux',  linux_acme_net.platform.to_s
    assert_equal '1.2.0',         darwin_acme_net.version.to_s
    assert_equal 'ruby',          darwin_acme_net.platform.to_s

    # everything not affected by the platform split stays identical.
    assert_equal(
      unpatched_summary(linux_report) - unpatched_summary(darwin_report),
      [['acme-net', '2.0.0', 'x86_64-linux', 'CVE-2099-0001', ['acme-web (~> 1.0)', 'acme-net (~> 2.0)']]]
    )

    # the classic whole-lockfile scan cannot explain this: it reports the
    # same three unpatched gems no matter which platform is deployed.
    full_report = Bundler::Audit::Scanner.new(
      File.join(FIXTURES,'platform_bundle'),'Gemfile.lock',database
    ).report

    assert_equal(
      %w[CVE-2099-0002 CVE-2099-0001 CVE-2099-0003].sort,
      full_report.unpatched_gems.map { |result| result.advisory.id }.sort
    )
  end

  def test_ruby_fallback_platform_uses_the_generic_builds
    report = scanner.report(RUBY)

    assert_equal(
      unpatched_summary(scanner.report(DARWIN)),
      unpatched_summary(report)
    )

    assert_equal '1.2.0', report.resolved_specs.find { |spec| spec.name == 'acme-net' }.version.to_s
  end

  def test_shared_and_cyclic_dependencies_converge
    report = scanner.report(LINUX)

    # acme-log is reachable via acme-json and via acme-web -> acme-net, but
    # is reported exactly once, with the shortest dependency path.
    acme_log_results = report.unpatched_gems.select { |result| result.gem.name == 'acme-log' }

    assert_equal 1, acme_log_results.length
    assert_equal ['acme-json (>= 0)', 'acme-log (>= 1.0)'], acme_log_results.first.path.map(&:to_s)

    # acme-shared is reachable via acme-left and acme-right; both paths are
    # equally short, so the stable lexicographic order decides.
    acme_shared_results = report.unpatched_gems.select { |result| result.gem.name == 'acme-shared' }

    assert_equal 1, acme_shared_results.length
    assert_equal ['acme-left (>= 0)', 'acme-shared (>= 1.0)'], acme_shared_results.first.path.map(&:to_s)

    # acme-cycle-a <-> acme-cycle-b form a cycle; the walk terminates and
    # each spec is resolved exactly once.
    assert_equal(
      %w[acme-cycle-a-1.0.0 acme-cycle-b-1.0.0],
      report.resolved_specs.map(&:full_name).grep(/cycle/)
    )
  end

  def test_results_do_not_depend_on_the_order_of_the_locked_specs
    [LINUX, DARWIN, RUBY].each do |platform|
      reference = scanner('platform_bundle').report(platform)
      reordered = scanner('platform_bundle_reordered').report(platform)

      assert_equal unpatched_summary(reference), unpatched_summary(reordered),
        "unpatched gems differ for #{platform} when the locked specs are reordered"
      assert_equal unresolved_summary(reference), unresolved_summary(reordered),
        "unresolved dependencies differ for #{platform} when the locked specs are reordered"
      assert_equal reference.resolved_specs.map(&:full_name), reordered.resolved_specs.map(&:full_name),
        "resolved specs differ for #{platform} when the locked specs are reordered"
    end
  end

  def test_unresolvable_branches_are_kept_and_explained
    report = scanner('platform_bundle_broken').report(LINUX)

    refute report.vulnerable?
    assert report.unresolved?

    assert_equal(
      [
        [:not_locked,           ['acme-app (>= 0)', 'acme-missing (~> 1.0)']],
        [:version_conflict,     ['acme-app (>= 0)', 'acme-strict (= 2.0.0)']],
        [:ambiguous,            ['acme-app (>= 0)', 'acme-vague (>= 1.0)']],
        [:no_matching_platform, ['acme-needs-windows (>= 0)', 'acme-winonly (>= 1.0)']]
      ],
      unresolved_summary(report)
    )

    messages = report.unresolved_dependencies.map(&:to_s)

    # each explanation names the constraint at which the walk stopped.
    assert messages[0].include?('acme-missing (~> 1.0)'),       messages[0]
    assert messages[1].include?('acme-strict (= 2.0.0)'),       messages[1]
    assert messages[1].include?('1.0.0'),                       messages[1]
    assert messages[2].include?('acme-vague (>= 1.0)'),         messages[2]
    assert messages[2].include?('acme-vague-1.0.0-x86_64-linux'), messages[2]
    assert messages[2].include?('acme-vague-2.0.0-x86_64-linux'), messages[2]
    assert messages[3].include?('acme-winonly (>= 1.0)'),       messages[3]
    assert messages[3].include?('x64-mingw32'),                 messages[3]

    # no version was picked arbitrarily for the broken branches: the gems
    # behind the ambiguous acme-vague edge are never resolved, while the
    # rest of the graph is still walked.
    assert_equal(
      %w[acme-app-1.0.0 acme-needs-windows-1.0.0],
      report.resolved_specs.map(&:full_name)
    )
  end

  def test_ignore_option_and_config_file_are_honored
    report = scanner.report(LINUX, ignore: ['CVE-2099-0001'])

    assert_equal(
      %w[CVE-2099-0002 CVE-2099-0003],
      report.unpatched_gems.map { |result| result.advisory.id }
    )

    configured_report = scanner('platform_bundle_config').report(LINUX)

    assert_equal(
      %w[CVE-2099-0001 CVE-2099-0003],
      configured_report.unpatched_gems.map { |result| result.advisory.id }
    )
  end

  def test_scan_can_start_from_a_subset_of_the_entry_dependencies
    report = scanner.report(LINUX, dependencies: ['acme-web'])

    assert_equal(
      %w[
        acme-ffi-1.4.0-x86_64-linux
        acme-log-1.1.0
        acme-net-2.0.0-x86_64-linux
        acme-web-1.0.0-x86_64-linux
      ],
      report.resolved_specs.map(&:full_name)
    )

    acme_log = report.unpatched_gems.find { |result| result.gem.name == 'acme-log' }

    assert_equal(
      ['acme-web (~> 1.0)', 'acme-net (~> 2.0)', 'acme-log (>= 1.0)'],
      acme_log.path.map(&:to_s)
    )
  end

  def test_unknown_entry_dependency_becomes_an_unresolved_branch
    report = scanner.report(LINUX, dependencies: ['acme-ghost'])

    refute report.vulnerable?
    assert report.unresolved?

    assert_equal(
      [[:not_locked, ['acme-ghost (>= 0)']]],
      unresolved_summary(report)
    )
  end

  def test_report_to_h_is_serializable_and_explainable
    report = scanner.report(LINUX)
    hash   = report.to_h

    assert_equal 'x86_64-linux', hash[:platform]
    assert_equal report.resolved_specs.map(&:full_name), hash[:resolved_specs]
    assert_equal report.results.map(&:to_h), hash[:results]

    acme_net = hash[:results].find { |result| result[:gem] && result[:gem][:name] == 'acme-net' }

    assert_equal 'x86_64-linux', acme_net[:platform]
    assert_equal(
      [{name: 'acme-web', requirement: '~> 1.0'}, {name: 'acme-net', requirement: '~> 2.0'}],
      acme_net[:path]
    )

    broken_hash = scanner('platform_bundle_broken').report(LINUX).to_h
    unresolved  = broken_hash[:results].select { |result| result[:type] == :unresolved_dependency }

    assert_equal 4, unresolved.length
    assert unresolved.all? { |result| result[:path].last[:requirement] }, 'every unresolved result names the constraint it stopped at'
  end

  def test_scanning_is_read_only
    watched = Dir[File.join(FIXTURES,'platform_bundle','*')] +
              Dir[File.join(ADVISORY_DB,'gems','*','*.yml')]

    before = watched.map { |path| [path, File.read(path)] }

    scanner.report(LINUX)
    scanner.report(DARWIN)

    before.each do |path, contents|
      assert_equal contents, File.read(path), "#{path} was modified by the scan"
    end
  end

end
