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

require 'bundler/audit/report'
require 'bundler/audit/results/unresolved_dependency'
require 'bundler/audit/results/platform_unpatched_gem'

module Bundler
  module Audit
    #
    # Represents the result of scanning a `Gemfile.lock` for a single
    # deployment platform.
    #
    # @since 0.9.1
    #
    class PlatformReport < Report

      # The platform that was scanned.
      #
      # @return [Gem::Platform]
      attr_reader :platform

      # The locked specs that were selected for the platform while walking
      # the dependency chain, sorted by name, version and platform.
      #
      # @return [Array<Bundler::LazySpecification>]
      attr_reader :resolved_specs

      # The dependency branches that could not be resolved for the platform.
      #
      # @return [Array<Results::UnresolvedDependency>]
      attr_reader :unresolved_dependencies

      #
      # Initializes the platform report.
      #
      # @param [Gem::Platform] platform
      #   The platform that was scanned.
      #
      # @param [Array<Bundler::LazySpecification>] resolved_specs
      #   The locked specs that were selected for the platform.
      #
      def initialize(platform,resolved_specs: [])
        @platform                = platform
        @resolved_specs          = resolved_specs
        @unresolved_dependencies = []

        super()
      end

      #
      # Appends a result to the report.
      #
      # @param [Results::PlatformUnpatchedGem, Results::UnresolvedDependency] result
      #
      def <<(result)
        super(result)

        case result
        when Results::UnresolvedDependency
          @unresolved_dependencies << result
        end

        return self
      end

      #
      # Determines if any vulnerable gems were found for the platform.
      #
      # @return [Boolean]
      #
      def vulnerable?
        !unpatched_gems.empty?
      end

      #
      # Determines if parts of the dependency chain could not be resolved
      # for the platform.
      #
      # @return [Boolean]
      #
      def unresolved?
        !@unresolved_dependencies.empty?
      end

      #
      # @return [Hash{Symbol => Object}]
      #
      def to_h
        super.merge(
          platform:       @platform.to_s,
          resolved_specs: @resolved_specs.map(&:full_name)
        )
      end

    end
  end
end
