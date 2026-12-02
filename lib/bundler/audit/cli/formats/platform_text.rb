#
# Copyright (c) 2013-2026 Hal Brodigan (postmodern.mod3 at gmail.com)
#
# bundler-audit is free software: you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation, either version 3 of the License, or
# (at your option) any later version.
#
# bundler-audit is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with bundler-audit.  If not, see <https://www.gnu.org/licenses/>.
#

require 'thor'
require 'bundler/audit/results/platform_unpatched_gem'
require 'bundler/audit/results/unresolved_dependency'

module Bundler
  module Audit
    class CLI < ::Thor
      module Formats
        #
        # The plain-text output format for {PlatformReport platform reports}.
        #
        # @since 0.10.0
        #
        module PlatformText
          #
          # Prints the platform-aware findings as plain-text.
          #
          # @param [PlatformReport] report
          #
          # @param [IO, File] output
          #
          def print_report(report,output=$stdout)
            original_stdout = $stdout
            $stdout = output

            say "Platform: ", :red
            say report.platform
            say

            report.each do |result|
              case result
              when Results::PlatformUnpatchedGem
                print_platform_advisory result
              when Results::UnresolvedDependency
                print_unresolved_dependency result
              end
            end

            if report.unresolved?
              say "Unresolved dependencies found!", :yellow
            end

            if report.vulnerable?
              say "Vulnerabilities found!", :red
            elsif !report.unresolved?
              say("No vulnerabilities found", :green) unless options.quiet?
            end

            $stdout = original_stdout
          end

          private

          def print_platform_advisory(result)
            gem      = result.gem
            advisory = result.advisory

            say "Name: ", :red
            say gem.name

            say "Version: ", :red
            say gem.version

            say "Gem platform: ", :red
            say result.gem_platform

            if advisory.cve
              say "CVE: ", :red
              say advisory.cve_id
            end

            if advisory.ghsa
              say "GHSA: ", :red
              say advisory.ghsa_id
            end

            say "Criticality: ", :red
            case advisory.criticality
            when :none     then say "None"
            when :low      then say "Low"
            when :medium   then say "Medium", :yellow
            when :high     then say "High", [:red, :bold]
            when :critical then say "Critical", [:red, :bold]
            else                say "Unknown"
            end

            say "URL: ", :red
            say advisory.url

            if options.verbose?
              say "Description:", :red
              say

              print_wrapped advisory.description, indent: 2
              say
            else
              say "Title: ", :red
              say advisory.title
            end

            unless advisory.patched_versions.empty?
              say "Solution: update to ", :red
              say advisory.patched_versions.map { |v| "'#{v}'" }.join(', ')
            else
              say "Solution: ", :red
              say "remove or disable this gem until a patch is available!", [:red, :bold]
            end

            say "Path: ", :red
            say result.path.map { |spec| print_spec(spec) }.join(' -> ')
            say
          end

          def print_unresolved_dependency(result)
            say "Unresolved dependency: ", :red
            say "#{result.name} (#{result.requirement})"

            say "Reason: ", :red
            say result.reason

            say "Path: ", :red
            if result.path.empty?
              say "(entry)"
            else
              say result.path.map { |spec| print_spec(spec) }.join(' -> ')
            end

            unless result.candidates.empty?
              say "Candidates: ", :red
              say result.candidates.map { |spec| print_spec(spec) }.join(', ')
            end
            say
          end

          def print_spec(spec)
            platform = if spec.platform.nil? || spec.platform.to_s == Gem::Platform::RUBY
                         Gem::Platform::RUBY
                       else
                         spec.platform.to_s
                       end

            "#{spec.name} (#{spec.version}-#{platform})"
          end
        end

        Formats.register :platform_text, PlatformText
      end
    end
  end
end
