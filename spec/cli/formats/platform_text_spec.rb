require 'spec_helper'
require 'bundler/audit/cli/formats'
require 'bundler/audit/cli/formats/platform_text'
require 'bundler/audit/platform_report'
require 'bundler/audit/results/platform_unpatched_gem'
require 'bundler/audit/results/unresolved_dependency'

describe Bundler::Audit::CLI::Formats::PlatformText do
  it "must register the 'platform_text' format" do
    expect(Bundler::Audit::CLI::Formats[:platform_text]).to be described_class
  end

  let(:options) { {} }

  subject do
    Bundler::Audit::CLI.new([],options).tap do |obj|
      obj.extend described_class
    end
  end

  describe "#print_report" do
    let(:platform) { 'x86_64-darwin' }
    let(:stdout)   { StringIO.new }

    def build_report(*results)
      Bundler::Audit::PlatformReport.new(platform,results)
    end

    before { subject.print_report(report,stdout) }

    let(:output) { stdout.string }
    let(:output_lines) { output.lines.map(&:chomp) }

    context "when no vulnerabilities were found" do
      let(:report) { build_report }

      it 'must print the platform' do
        expect(output_lines).to include("Platform: #{platform}")
      end

      it 'must print "No vulnerabilities found"' do
        expect(output_lines).to include('No vulnerabilities found')
      end

      context "when :quiet is enabled" do
        let(:options) { {quiet: true} }

        it "should print no summary line" do
          expect(output_lines).not_to include('No vulnerabilities found')
        end
      end
    end

    context "when the report contains a PlatformUnpatchedGem" do
      let(:gem) do
        Bundler::LazySpecification.new(
          'test', Gem::Version.new('0.1.0'), Gem::Platform::RUBY
        )
      end

      let(:advisory) do
        Bundler::Audit::Advisory.load(Fixtures.join('advisory','CVE-2020-1234.yml'))
      end

      let(:result) do
        Bundler::Audit::Results::PlatformUnpatchedGem.new(
          gem, advisory, [gem], platform
        )
      end

      let(:report) { build_report(result) }

      it "must print 'Name: ...'" do
        expect(output_lines).to include("Name: #{gem.name}")
      end

      it "must print 'Version: ...'" do
        expect(output_lines).to include("Version: #{gem.version}")
      end

      it "must print 'Gem platform: ...'" do
        expect(output_lines).to include('Gem platform: ruby')
      end

      it "must print the dependency path" do
        expect(output_lines).to include("Path: test (0.1.0-ruby)")
      end

      it 'must print "Vulnerabilities found!"' do
        expect(output_lines).to include('Vulnerabilities found!')
      end
    end

    context "when the report contains an UnresolvedDependency" do
      let(:result) do
        Bundler::Audit::Results::UnresolvedDependency.new(
          platform:    platform,
          name:        'test',
          requirement: Gem::Requirement.new('>= 2.0'),
          reason:      'no locked spec named "test"',
          reason_code: :missing
        )
      end

      let(:report) { build_report(result) }

      it "must print the unresolved dependency" do
        expect(output_lines).to include('Unresolved dependency: test (>= 2.0)')
      end

      it "must print the reason" do
        expect(output_lines).to include('no locked spec named "test"')
      end

      it 'must print "Unresolved dependencies found!"' do
        expect(output_lines).to include('Unresolved dependencies found!')
      end

      it "must not claim a clean result" do
        expect(output_lines).not_to include('No vulnerabilities found')
      end
    end
  end
end
