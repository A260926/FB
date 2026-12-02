require 'spec_helper'
require 'bundler/audit/platform_scanner'
require 'bundler/audit/platform_report'
require 'bundler/audit/results/platform_unpatched_gem'
require 'bundler/audit/results/unresolved_dependency'

describe Bundler::Audit::PlatformScanner do
  let(:advisory_database) do
    Bundler::Audit::Database.new(
      Fixtures.join('platform_advisories')
    )
  end

  let(:bundle)    { 'platform_demo' }
  let(:directory) { File.join('spec','bundle',bundle) }

  subject do
    described_class.new('x86_64-linux',directory,'Gemfile.lock',advisory_database)
  end

  describe "#initialize" do
    it "must parse the lockfile" do
      expect(subject.lockfile).to be_kind_of(Bundler::LockfileParser)
    end

    it "must expose the deployment platform" do
      expect(subject.platform_name).to eq('x86_64-linux')
    end

    it "must accept a Gem::Platform argument" do
      scanner = described_class.new(
        Gem::Platform.new('x86_64-darwin'),directory,'Gemfile.lock',advisory_database
      )

      expect(scanner.platform_name).to eq('x86_64-darwin')
    end

    context "when the platform is empty" do
      it "must raise InvalidPlatform" do
        expect {
          described_class.new('',directory,'Gemfile.lock',advisory_database)
        }.to raise_error(described_class::InvalidPlatform)
      end
    end

    context "when the platform is unknown" do
      it "must raise InvalidPlatform" do
        expect {
          described_class.new('not-a-platform',directory,'Gemfile.lock',advisory_database)
        }.to raise_error(described_class::InvalidPlatform, /not-a-platform/)
      end
    end

    context "when the lockfile does not exist" do
      it "must raise Bundler::GemfileLockNotFound" do
        expect {
          described_class.new('x86_64-linux','spec/bundle/nonexistent','Gemfile.lock',advisory_database)
        }.to raise_error(Bundler::GemfileLockNotFound)
      end
    end

    context "when a .bundler-audit.yml config file exists" do
      let(:bundle) { 'platform_graph_with_dot_configuration' }

      it "must load the ignore list from the config" do
        expect(subject.config.ignore).to include('CVE-2088-0001')
      end
    end

    context "when given an entry dependency that is not locked" do
      it "must raise InvalidEntry" do
        expect {
          described_class.new(
            'x86_64-linux',directory,'Gemfile.lock',advisory_database,
            '.bundler-audit.yml',['not-locked']
          )
        }.to raise_error(described_class::InvalidEntry, /not-locked/)
      end
    end

    context "when given locked entry dependencies" do
      it "must record the entries" do
        scanner = described_class.new(
          'x86_64-linux',directory,'Gemfile.lock',advisory_database,
          '.bundler-audit.yml',['fictional-root']
        )

        expect(scanner.entries.map(&:name)).to eq(['fictional-root'])
      end
    end

    context "when no entries are given" do
      it "must default to the lockfile DEPENDENCIES" do
        expect(subject.entries.map(&:name)).to eq(['fictional-root'])
      end
    end
  end

  describe "#scan" do
    context "when the platform selects a patched platform build" do
      subject do
        described_class.new('x86_64-darwin',directory,'Gemfile.lock',advisory_database)
      end

      it "must find the vulnerable generic leaf build" do
        results = subject.scan.to_a

        expect(results.map(&:to_s)).to eq(['FICTIONAL-LEAF-1'])
        expect(results.first.gem.version.to_s).to eq('1.0.0')
      end
    end

    context "when the platform selects a patched generic build" do
      it "must not report the vulnerable leaf" do
        expect(subject.scan.to_a).to be_empty
      end
    end

    context "when no platform build matches and the generic ruby build is the fallback" do
      subject do
        described_class.new('arm64-darwin',directory,'Gemfile.lock',advisory_database)
      end

      it "must fall back to the generic ruby build and report its dependencies" do
        results = subject.scan.to_a

        expect(results.map(&:to_s)).to eq(['FICTIONAL-LEAF-1'])
        expect(results.first.path[1].platform.to_s).to eq('ruby')
        expect(results.first.gem.version.to_s).to eq('1.0.0')
      end
    end

    context "when the same actual spec is reachable by several paths" do
      let(:bundle) { 'platform_graph' }

      it "must report it once with the shortest deterministic path" do
        results = subject.scan.to_a
        leaves  = results.select do |result|
          result.kind_of?(Bundler::Audit::Results::PlatformUnpatchedGem) &&
            result.gem.name == 'fictional-leaf'
        end

        expect(leaves.size).to eq(1)
        expect(leaves.first.path.map(&:name)).to eq(
          ['fictional-root','fictional-alpha','fictional-leaf']
        )
      end

      it "must converge a cyclic graph instead of looping" do
        results = subject.scan.to_a

        expect(results).not_to be_empty
      end

      it "must converge duplicate unresolved branches" do
        results = subject.scan.to_a
        unresolved = results.select do |result|
          result.kind_of?(Bundler::Audit::Results::UnresolvedDependency)
        end

        leaf_missing = unresolved.select do |result|
          result.name == 'fictional-missing'
        end

        expect(leaf_missing.size).to eq(1)
      end

      it "must keep unresolved branches with the constraint that stopped them" do
        results = subject.scan.to_a
        unresolved = results.select do |result|
          result.kind_of?(Bundler::Audit::Results::UnresolvedDependency)
        end

        by_name = unresolved.each_with_object({}) do |result,hash|
          hash[result.name] = result
        end

        expect(by_name['fictional-missing'].reason_code).to eq(:missing)
        expect(by_name['fictional-leaf'].reason_code).to eq(:version)
        expect(by_name['fictional-leaf'].reason).to match(/>=\s*5\.0/)
      end

      it "must report ambiguity instead of guessing a version" do
        results = subject.scan.to_a
        choice = results.find do |result|
          result.kind_of?(Bundler::Audit::Results::UnresolvedDependency) &&
            result.name == 'fictional-choice'
        end

        expect(choice).not_to be_nil
        expect(choice.reason_code).to eq(:ambiguous)
        expect(choice.candidates.map { |spec| spec.version.to_s }).to eq(%w[1.0.0 2.0.0])
      end

      it "must report java-only builds as incompatible with linux" do
        results = subject.scan.to_a
        java = results.find do |result|
          result.kind_of?(Bundler::Audit::Results::UnresolvedDependency) &&
            result.name == 'fictional-java-only'
        end

        expect(java).not_to be_nil
        expect(java.reason_code).to eq(:platform)
      end
    end

    context "when a platform build and a generic build share the same version" do
      let(:bundle) { 'platform_demo' }

      it "must prefer the platform build over the generic build" do
        results = subject.scan.to_a

        expect(results).to be_empty
      end
    end

    context "when a compatible universal build exists" do
      let(:bundle) { 'platform_universal' }
      let(:platform) { 'arm64-darwin' }

      subject do
        described_class.new(platform,File.join('spec','bundle',bundle),'Gemfile.lock',advisory_database)
      end

      it "must use the compatible universal build" do
        results = subject.scan.to_a
        leaf    = results.find { |result| result.gem.name == 'fictional-leaf' }

        expect(leaf.gem.version.to_s).to eq('1.0.0')
        expect(leaf.path.last.platform.to_s).to eq('ruby')
        expect(leaf.path[1].platform.to_s).to eq('universal-darwin')
      end
    end

    context "when called without a block" do
      it "must return an Enumerator" do
        expect(subject.scan).to be_kind_of(Enumerator)
      end
    end

    context "with the :ignore option" do
      subject do
        described_class.new('x86_64-darwin',directory,'Gemfile.lock',advisory_database)
      end

      it "must skip ignored advisories" do
        expect(subject.scan.to_a).not_to be_empty
        expect(subject.scan(ignore: ['CVE-2088-0001']).to_a).to be_empty
      end
    end

    context "with the config ignore list" do
      let(:bundle) { 'platform_graph_with_dot_configuration' }

      it "must skip ignored advisories" do
        expect(subject.scan.to_a).to be_empty
      end
    end
  end

  describe "#report" do
    it "must return a PlatformReport" do
      report = subject.report

      expect(report).to be_kind_of(Bundler::Audit::PlatformReport)
      expect(report.platform).to eq('x86_64-linux')
    end

    it "must include the platform in the report" do
      report = subject.report

      expect(report.to_h[:platform]).to eq('x86_64-linux')
    end

    context "when vulnerabilities are found" do
      subject do
        described_class.new('x86_64-darwin',directory,'Gemfile.lock',advisory_database)
      end

      it "must be vulnerable" do
        expect(subject.report.vulnerable?).to be(true)
      end
    end

    context "when no vulnerabilities are found" do
      it "must not be vulnerable" do
        expect(subject.report.vulnerable?).to be(false)
        expect(subject.report.complete?).to be(true)
      end
    end
  end

  describe "result convergence" do
    let(:bundle) { 'platform_graph' }
    let(:platform) { 'x86_64-linux' }

    subject do
      described_class.new(platform,File.join('spec','bundle',bundle),'Gemfile.lock',advisory_database)
    end

    it "must not report the same actual spec twice for one advisory" do
      results = subject.scan.to_a
      keys    = results.map(&:to_s)

      expect(keys).to eq(keys.uniq)
    end

    it "must give each reported spec a shortest path" do
      results = subject.scan.to_a
      paths   = results.map(&:path)

      paths.each do |path|
        expect(path).not_to be_empty
      end
    end

    it "must order results deterministically" do
      first  = subject.scan.to_a.map { |result| result.to_h }
      second = subject.scan.to_a.map { |result| result.to_h }

      expect(first).to eq(second)
    end
  end

  describe "lockfile ordering independence" do
    let(:bundle) { 'platform_demo' }
    let(:platform) { 'x86_64-darwin' }

    it "must not be affected by the order of specs in the lockfile" do
      original = described_class.new(
        platform, directory, 'Gemfile.lock', advisory_database
      ).scan.to_a

      reordered = described_class.new(
        platform, 'spec/bundle/platform_demo_reordered', 'Gemfile.lock',
        advisory_database
      ).scan.to_a

      expect(reordered.map(&:to_h)).to eq(original.map(&:to_h))
    end
  end
end

describe Bundler::Audit::PlatformReport do
  let(:platform) { 'x86_64-darwin' }

  let(:advisory) do
    Bundler::Audit::Advisory.load(Fixtures.join('advisory','CVE-2020-1234.yml'))
  end

  let(:locked_gem) do
    Bundler::LazySpecification.new(
      'test', Gem::Version.new('1.0.0'), Gem::Platform::RUBY
    )
  end

  let(:result) do
    Bundler::Audit::Results::PlatformUnpatchedGem.new(
      locked_gem, advisory, [locked_gem], platform
    )
  end

  subject { described_class.new(platform,[result]) }

  it "must expose the platform" do
    expect(subject.platform).to eq(platform)
  end

  it "must collect platform unpatched gems" do
    expect(subject.unpatched_gems).to eq([result])
  end

  it "must be vulnerable" do
    expect(subject.vulnerable?).to be(true)
  end

  it "must be complete" do
    expect(subject.complete?).to be(true)
  end

  it "must include the platform in to_h" do
    expect(subject.to_h[:platform]).to eq(platform)
  end
end

describe Bundler::Audit::Results::UnresolvedDependency do
  let(:requirement) { Gem::Requirement.new('>= 2.0') }

  subject do
    described_class.new(
      platform:    'x86_64-linux',
      parent:      nil,
      name:        'fictional-missing',
      requirement: requirement,
      reason:      'no locked spec named "fictional-missing"',
      reason_code: :missing,
      path:        []
    )
  end

  it "must expose the constraint" do
    expect(subject.requirement.to_s).to eq('>= 2.0')
  end

  it "must know it is a constraint failure" do
    expect(subject.constraint_failure?).to be(true)
  end

  it "must be equal to an identical unresolved branch" do
    other = described_class.new(
      platform:    'x86_64-linux',
      name:        'fictional-missing',
      requirement: Gem::Requirement.new('>= 2.0'),
      reason_code: :missing
    )

    expect(subject).to eq(other)
  end

  it "must be different across platforms" do
    other = described_class.new(
      platform:    'x86_64-darwin',
      name:        'fictional-missing',
      requirement: Gem::Requirement.new('>= 2.0'),
      reason_code: :missing
    )

    expect(subject).not_to eq(other)
  end

  it "must serialize to a Hash" do
    hash = subject.to_h

    expect(hash[:type]).to eq(:unresolved_dependency)
    expect(hash[:platform]).to eq('x86_64-linux')
    expect(hash[:requirement]).to eq('>= 2.0')
    expect(hash[:reason_code]).to eq(:missing)
  end

  context "when the failure is an ambiguity" do
    subject do
      described_class.new(
        platform:    'x86_64-linux',
        name:        'fictional-choice',
        requirement: Gem::Requirement.new('>= 1.0'),
        reason:      'multiple locked specs',
        reason_code: :ambiguous
      )
    end

    it "must not be treated as a hard constraint failure" do
      expect(subject.constraint_failure?).to be(false)
    end
  end
end
