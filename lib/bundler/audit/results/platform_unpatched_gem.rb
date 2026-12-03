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

require 'bundler/audit/results/unpatched_gem'

module Bundler
  module Audit
    module Results
      #
      # Represents a gem version with known vulnerabilities that was reached
      # by walking the dependency chain for a single deployment platform.
      #
      # @since 0.9.1
      #
      class PlatformUnpatchedGem < UnpatchedGem

        # The dependency path from one of the application's entry
        # dependencies to the vulnerable gem. When the gem is reachable
        # through multiple paths, this is the shortest one; equally short
        # paths are tie-broken by a stable (lexicographic) order.
        #
        # @return [Array<DependencyStep>]
        attr_reader :path

        #
        # Initializes the platform unpatched gem result.
        #
        # @param [Gem::Specification] gem
        #   The specification of the vulnerable gem.
        #
        # @param [Advisory] advisory
        #   The advisory documenting the vulnerability.
        #
        # @param [Array<DependencyStep>] path
        #   The dependency path that pulled the gem in.
        #
        def initialize(gem,advisory,path)
          super(gem,advisory)

          @path = path
        end

        #
        # Converts the platform unpatched gem result into a Hash.
        #
        # @return [Hash{Symbol => Object}]
        #
        def to_h
          super.merge(
            platform: @gem.platform.to_s,
            path:     @path.map(&:to_h)
          )
        end

      end
    end
  end
end
