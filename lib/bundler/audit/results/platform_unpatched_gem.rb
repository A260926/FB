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
      # Represents a locked gem specification that is used on a specific
      # deployment platform and has known vulnerabilities.
      #
      # Unlike {UnpatchedGem}, the gem platform and the shortest dependency
      # path that reached the specification are reported as well, so the
      # finding can be explained for that platform.
      #
      # @since 0.10.0
      #
      class PlatformUnpatchedGem < UnpatchedGem

        # The deployment platform the graph was resolved for.
        #
        # @return [String]
        attr_reader :platform

        # The shortest dependency path to the specification.
        #
        # @return [Array<Bundler::LazySpecification>]
        attr_reader :path

        #
        # Initializes the platform unpatched gem result.
        #
        # @param [Bundler::LazySpecification] gem
        #   The locked specification that would be installed.
        #
        # @param [Advisory] advisory
        #   The advisory documenting the vulnerability.
        #
        # @param [Array<Bundler::LazySpecification>] path
        #   The shortest dependency path to the specification.
        #
        # @param [String] platform
        #   The deployment platform.
        #
        def initialize(gem,advisory,path,platform)
          super(gem,advisory)

          @path     = path
          @platform = platform
        end

        #
        # The locked platform of the gem build.
        #
        # @return [String]
        #
        def gem_platform
          platform_of(@gem)
        end

        #
        # Compares this result to another result.
        #
        # @param [Result] other
        #
        # @return [Boolean]
        #
        def ==(other)
          super(other) &&
            other.respond_to?(:platform) &&
            @platform == other.platform &&
            gem_platform == other.gem_platform
        end

        #
        # Converts the result into a Hash.
        #
        # @return [Hash{Symbol => Object}]
        #
        def to_h
          {
            type:     :platform_unpatched_gem,
            platform: @platform,
            gem:      {
              name:     @gem.name,
              version:  @gem.version,
              platform: gem_platform
            },
            advisory: @advisory.to_h,
            path:     @path.map do |spec|
                        {
                          name:     spec.name,
                          version:  spec.version,
                          platform: platform_of(spec)
                        }
                      end
          }
        end

        #
        # The deterministic key of the specification path.
        #
        # @return [Array<String>]
        #
        def path_key
          @path.map { |spec| "#{spec.name}-#{spec.version}-#{platform_of(spec)}" }
        end

        private

        #
        # Determines the platform of a locked specification.
        #
        # @param [Bundler::LazySpecification] spec
        #
        # @return [String]
        #
        def platform_of(spec)
          if spec.platform.nil? || spec.platform.to_s == Gem::Platform::RUBY
            Gem::Platform::RUBY
          else
            spec.platform.to_s
          end
        end

      end
    end
  end
end
