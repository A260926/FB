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
      # Represents a dependency branch that could not be resolved unambiguously
      # for a deployment platform.
      #
      # The branch is kept pending instead of guessing a gem version: the
      # result records the locked parent spec, the dependency that could not
      # be satisfied, and the constraint that stopped the resolution.
      #
      # @since 0.10.0
      #
      class UnresolvedDependency < Result

        # The deployment platform the graph was resolved for.
        #
        # @return [String]
        attr_reader :platform

        # The locked specification that declared the dependency, or `nil`
        # for a top-level entry.
        #
        # @return [Bundler::LazySpecification, nil]
        attr_reader :parent

        # The dependency name that could not be resolved.
        #
        # @return [String]
        attr_reader :name

        # The version requirement that could not be satisfied.
        #
        # @return [Gem::Requirement, nil]
        attr_reader :requirement

        # A human readable explanation.
        #
        # @return [String]
        attr_reader :reason

        # The machine readable reason code.
        #
        # @return [:missing, :version, :platform, :ambiguous]
        attr_reader :reason_code

        # The dependency path leading up to the unresolved branch.
        #
        # @return [Array<Bundler::LazySpecification>]
        attr_reader :path

        # The locked specifications that were considered.
        #
        # @return [Array<Bundler::LazySpecification>]
        attr_reader :candidates

        #
        # Initializes the unresolved dependency result.
        #
        # @param [Hash] options
        #
        # @option options [String] :platform
        # @option options [Bundler::LazySpecification, nil] :parent
        # @option options [String] :name
        # @option options [Gem::Requirement, nil] :requirement
        # @option options [String] :reason
        # @option options [Symbol] :reason_code
        # @option options [Array<Bundler::LazySpecification>] :path
        # @option options [Array<Bundler::LazySpecification>] :candidates
        #
        def initialize(options={})
          @platform    = options[:platform]
          @parent      = options[:parent]
          @name        = options[:name]
          @requirement = options[:requirement]
          @reason      = options[:reason]
          @reason_code = options[:reason_code]
          @path        = options[:path] || []
          @candidates  = options[:candidates] || []
        end

        #
        # Whether the branch failed because the lockfile could not satisfy
        # a constraint (`:version`, `:missing`) rather than because the
        # platform could not be matched (`:platform`) or because more than
        # one locked build remained (`:ambiguous`).
        #
        # @return [Boolean]
        #
        def constraint_failure?
          [:missing, :version].include?(@reason_code)
        end

        #
        # Compares this result to another result.
        #
        # @param [Result] other
        #
        # @return [Boolean]
        #
        def ==(other)
          self.class == other.class &&
            @platform == other.platform &&
            @name == other.name &&
            @requirement == other.requirement &&
            @reason_code == other.reason_code &&
            path_key == other.path_key
        end

        #
        # Converts the result into a Hash.
        #
        # @return [Hash{Symbol => Object}]
        #
        def to_h
          {
            type:        :unresolved_dependency,
            platform:    @platform,
            name:        @name,
            requirement: @requirement && @requirement.to_s,
            reason:      @reason,
            reason_code: @reason_code,
            parent:      @parent && {
              name:     @parent.name,
              version:  @parent.version,
              platform: platform_of(@parent)
            },
            path:        @path.map do |spec|
                           {
                             name:     spec.name,
                             version:  spec.version,
                             platform: platform_of(spec)
                           }
                         end,
            candidates:  @candidates.map do |spec|
                           {
                             name:     spec.name,
                             version:  spec.version,
                             platform: platform_of(spec)
                           }
                         end
          }
        end

        #
        # Converts the result to a String.
        #
        # @return [String]
        #
        def to_s
          label = @parent ? "#{@parent.name} (#{@parent.version})" : 'entry'
          "#{label} -> #{@name} (#{@requirement})"
        end

        #
        # The deterministic key of the dependency path.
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
