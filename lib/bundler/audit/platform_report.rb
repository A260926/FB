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

require 'bundler/audit/results/platform_unpatched_gem'
require 'bundler/audit/results/unresolved_dependency'
require 'bundler/audit/version'

require 'time'

module Bundler
  module Audit
    #
    # Represents the result of a platform-aware scan.
    #
    # @since 0.10.0
    #
    class PlatformReport

      include Enumerable

      # The version of `bundler-audit` which created the report.
      #
      # @return [String]
      attr_reader :version

      # The time when the report was generated.
      #
      # @return [Time]
      attr_reader :created_at

      # The deployment platform the dependency graph was resolved for.
      #
      # @return [String]
      attr_reader :platform

      # The list of all results.
      #
      # @return [Array<Results::PlatformUnpatchedGem, Results::UnresolvedDependency>]
      attr_reader :results

      # The vulnerable gem results.
      #
      # @return [Array<Results::PlatformUnpatchedGem>]
      attr_reader :unpatched_gems

      # The unresolved dependency results.
      #
      # @return [Array<Results::UnresolvedDependency>]
      attr_reader :unresolved_dependencies

      #
      # Initializes the platform report.
      #
      # @param [String] platform
      #
      # @param [#each] results
      #
      def initialize(platform,results=[])
        @version    = VERSION
        @created_at = Time.now
        @platform   = platform

        @results                = []
        @unpatched_gems         = []
        @unresolved_dependencies = []

        results.each { |result| self << result }
      end

      #
      # Enumerates over the results.
      #
      # @yield [result]
      #
      # @return [Enumerator]
      #
      def each(&block)
        @results.each(&block)
      end

      #
      # Appends a result to the report.
      #
      # @param [Results::PlatformUnpatchedGem, Results::UnresolvedDependency] result
      #
      def <<(result)
        @results << result

        case result
        when Results::PlatformUnpatchedGem
          @unpatched_gems << result
        when Results::UnresolvedDependency
          @unresolved_dependencies << result
        end

        return self
      end

      #
      # Determines if any locked gem specification was found to be
      # vulnerable.
      #
      # @return [Boolean]
      #
      def vulnerable?
        !@unpatched_gems.empty?
      end

      #
      # Determines if there are unresolved dependency branches.
      #
      # @return [Boolean]
      #
      def unresolved?
        !@unresolved_dependencies.empty?
      end

      #
      # Determines if the dependency graph could be resolved completely
      # without leaving any pending branches.
      #
      # @return [Boolean]
      #
      def complete?
        !unresolved?
      end

      #
      # Determines if the report requires attention, either because a
      # vulnerability was found or because a branch could not be resolved.
      #
      # @return [Boolean]
      #
      def failed?
        vulnerable? || unresolved?
      end

      #
      # @yield [advisory]
      #
      # @return [Enumerator]
      #
      def each_advisory
        return enum_for(__method__) unless block_given?

        @unpatched_gems.each { |result| yield result.advisory }
      end

      #
      # @return [Array<Advisory>]
      #
      def advisories
        @unpatched_gems.map(&:advisory)
      end

      #
      # @yield [gem]
      #
      # @return [Enumerator]
      #
      def each_vulnerable_gem
        return enum_for(__method__) unless block_given?

        @unpatched_gems.each { |result| yield result.gem }
      end

      #
      # @return [Array<Bundler::LazySpecification>]
      #
      def vulnerable_gems
        @unpatched_gems.map(&:gem)
      end

      #
      # @return [Hash{Symbol => Object}]
      #
      def to_h
        {
          version:    @version,
          created_at: @created_at,
          platform:   @platform,
          results:    @results.map(&:to_h)
        }
      end

    end
  end
end
