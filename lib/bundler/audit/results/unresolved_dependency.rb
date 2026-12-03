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

require 'bundler/audit/results/result'

module Bundler
  module Audit
    module Results
      #
      # Represents a dependency edge that could not be resolved to a single
      # locked spec for the scanned platform. The branch is kept as-is so
      # the report can explain at which constraint the dependency walk
      # stopped, instead of arbitrarily picking a version to install.
      #
      # @since 0.9.1
      #
      class UnresolvedDependency < Result

        # The dependency path from one of the application's entry
        # dependencies to the dependency that could not be resolved. The
        # last step is the unresolvable dependency itself and names the
        # constraint at which the walk stopped.
        #
        # @return [Array<DependencyStep>]
        attr_reader :path

        # Why the dependency could not be resolved.
        #
        # @return [:not_locked, :no_matching_platform, :version_conflict, :ambiguous]
        attr_reader :reason

        # The platform that was being scanned.
        #
        # @return [Gem::Platform]
        attr_reader :platform

        # Additional details explaining the failure (ex: `:locked_platforms`,
        # `:locked_versions` or `:candidates`).
        #
        # @return [Hash{Symbol => Object}]
        attr_reader :details

        #
        # Initializes the unresolved dependency result.
        #
        # @param [Array<DependencyStep>] path
        #   The dependency path, ending in the unresolvable dependency.
        #
        # @param [:not_locked, :no_matching_platform, :version_conflict, :ambiguous] reason
        #   Why the dependency could not be resolved.
        #
        # @param [Gem::Platform] platform
        #   The platform that was being scanned.
        #
        # @param [Hash{Symbol => Object}] details
        #   Additional details explaining the failure.
        #
        def initialize(path,reason,platform,details={})
          @path     = path
          @reason   = reason
          @platform = platform
          @details  = details
        end

        #
        # The name of the unresolvable dependency.
        #
        # @return [String]
        #
        def name
          @path.last.name
        end

        #
        # The constraint at which the dependency walk stopped.
        #
        # @return [String]
        #
        def requirement
          @path.last.requirement
        end

        #
        # Converts the unresolved dependency into a human readable
        # explanation naming the constraint at which the walk stopped.
        #
        # @return [String]
        #
        def to_s
          step = @path.last.to_s

          case @reason
          when :not_locked
            "#{step} is not locked in the lockfile"
          when :no_matching_platform
            "#{step} has no locked build compatible with platform #{@platform} " \
            "(locked platforms: #{@details[:locked_platforms].join(', ')})"
          when :version_conflict
            "#{step} is not satisfied by any locked version compatible with " \
            "platform #{@platform} " \
            "(locked versions: #{@details[:locked_versions].join(', ')})"
          when :ambiguous
            "#{step} matches more than one locked spec for platform " \
            "#{@platform}: #{@details[:candidates].join(', ')}"
          else
            "#{step} could not be resolved for platform #{@platform}"
          end
        end

        #
        # Converts the unresolved dependency into a Hash.
        #
        # @return [Hash{Symbol => Object}]
        #
        def to_h
          {
            type:     :unresolved_dependency,
            platform: @platform.to_s,
            path:     @path.map(&:to_h),
            reason:   @reason,
            details:  @details
          }
        end

      end
    end
  end
end
