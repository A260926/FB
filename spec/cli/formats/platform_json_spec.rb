require 'spec_helper'
require 'bundler/audit/cli/formats'
require 'bundler/audit/cli/formats/platform_json'
require 'bundler/audit/platform_report'
require 'bundler/audit/results/platform_unpatched_gem'
require 'bundler/audit/results/unresolved_dependency'

describe Bundler::Audit::CLI::Formats::PlatformJSON do
  it "must register the 'platform_json' format" do
    expect(Bundler::Audit::CLI::Formats[:platform_json]).to be described_class
  end

  let(:options) { {} }

  subject do
    Bundler::Audit::CLI.new([],options).tap do |obj|
      obj.extend described_class
    end
  end

  describe "#print_report" do
    let(:platform) { 'x86_64-linux' }
    let(:stdout)   { StringIO.new }

    def build_report(*results)
      Bundler::Audit::PlatformReport.new(platform,results)
    end

    before { subject.print_report(report,stdout) }

    let(:output) { stdout.string }
    let(:output_json) { JSON.parse(output, symbolize_names: true) }

    context "when no vulnerabilities were found" do
      let(:report) { build_report }

      it "must output a JSON hash" do
        expect(output_json).to be_kind_of(Hash)
      end

      it 'must output a "platform" key' do
        expect(output_json[:platform]).to eq(platform)
      end

      it 'must output a "results" key with an empty Array' do
        expect(output_json[:results]).to be_kind_of(Array)
        expect(output_json[:results]).to be_empty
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

      it 'must output a "platform_unpatched_gem" result' do
        expect(output_json[:results][0][:type]).to eq('platform_unpatched_gem')
        expect(output_json[:results][0][:platform]).to eq(platform)
        expect(output_json[:results][0][:gem][:name]).to eq(gem.name)
        expect(output_json[:results][0][:gem][:version]).to eq(gem.version.to_s)
        expect(output_json[:results][0][:gem][:platform]).to eq('ruby')
        expect(output_json[:results][0][:advisory][:id]).to eq(advisory.id)
        expect(output_json[:results][0][:path]).to eq(
          [{name: gem.name, version: gem.version, platform: 'ruby'}]
        )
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

      it 'must output an "unresolved_dependency" result' do
        expect(output_json[:results][0][:type]).to eq('unresolved_dependency')
        expect(output_json[:results][0][:name]).to eq('test')
        expect(output_json[:results][0][:requirement]).to eq('>= 2.0')
        expect(output_json[:results][0][:reason_code]).to eq('missing')
      end
    end
  end
end
