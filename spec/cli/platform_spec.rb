require 'spec_helper'
require 'bundler/audit/cli'
require 'bundler/audit/platform_report'
require 'bundler/audit/results/unresolved_dependency'

describe Bundler::Audit::CLI do
  describe "#platform" do
    let(:platform)  { 'x86_64-linux' }
    let(:directory) { 'spec/bundle/platform_demo' }
    let(:database)  { double(Bundler::Audit::Database) }

    context "when the platform is unknown" do
      before do
        allow(Bundler::Audit::Database).to receive(:exists?).and_return(true)
        allow(Bundler::Audit::Database).to receive(:new).and_return(database)
        allow(Bundler::Audit::PlatformScanner).to receive(:new).and_raise(
          Bundler::Audit::PlatformScanner::InvalidPlatform,
          'unknown deployment platform: "not-a-platform"'
        )
      end

      it "must print the error and exit with 1" do
        expect {
          expect {
            subject.platform('not-a-platform', directory)
          }.to output(/unknown deployment platform/).to_stderr
        }.to raise_error(SystemExit) do |error|
          expect(error.success?).to eq(false)
          expect(error.status).to eq(1)
        end
      end
    end

    context "when an entry dependency is not locked" do
      before do
        allow(Bundler::Audit::Database).to receive(:exists?).and_return(true)
        allow(Bundler::Audit::Database).to receive(:new).and_return(database)
        allow(Bundler::Audit::PlatformScanner).to receive(:new).and_raise(
          Bundler::Audit::PlatformScanner::InvalidEntry,
          'entry dependency "nope" is not locked in the Gemfile.lock'
        )
      end

      it "must print the error and exit with 1" do
        expect {
          expect {
            subject.platform(platform, directory)
          }.to output(/is not locked/).to_stderr
        }.to raise_error(SystemExit) do |error|
          expect(error.success?).to eq(false)
          expect(error.status).to eq(1)
        end
      end
    end

    context "when the advisory database is missing" do
      before do
        allow(Bundler::Audit::Database).to receive(:exists?).and_return(false)
      end

      it "must print the error and exit with 1" do
        expect {
          expect {
            subject.platform(platform, directory)
          }.to output(/Advisory database not found/).to_stderr
        }.to raise_error(SystemExit) do |error|
          expect(error.success?).to eq(false)
          expect(error.status).to eq(1)
        end
      end
    end

    context "when no vulnerabilities are found" do
      let(:report) { Bundler::Audit::PlatformReport.new(platform) }

      before do
        allow(Bundler::Audit::Database).to receive(:exists?).and_return(true)
        allow(Bundler::Audit::Database).to receive(:new).and_return(database)
        allow(Bundler::Audit::PlatformScanner).to receive(:new).
          and_return(double(report: report))
      end

      it "must not exit" do
        expect { subject.platform(platform, directory) }.not_to raise_error
      end

      it "must print the clean result" do
        expect { subject.platform(platform, directory) }.
          to output(/No vulnerabilities found/).to_stdout
      end
    end

    context "when an unresolved dependency was found" do
      let(:result) do
        Bundler::Audit::Results::UnresolvedDependency.new(
          platform:    platform,
          name:        'test',
          requirement: Gem::Requirement.new('>= 2.0'),
          reason:      'no locked spec named "test"',
          reason_code: :missing
        )
      end

      let(:report) { Bundler::Audit::PlatformReport.new(platform,[result]) }

      before do
        allow(Bundler::Audit::Database).to receive(:exists?).and_return(true)
        allow(Bundler::Audit::Database).to receive(:new).and_return(database)
        allow(Bundler::Audit::PlatformScanner).to receive(:new).
          and_return(double(report: report))
      end

      it "must exit with 1" do
        expect {
          subject.platform(platform, directory)
        }.to raise_error(SystemExit) do |error|
          expect(error.success?).to eq(false)
          expect(error.status).to eq(1)
        end
      end
    end
  end
end
