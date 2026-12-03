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

module Bundler
  module Audit
    module Results
      #
      # Represents a single step in a dependency path: the gem that was
      # required and the version constraint that pulled it into the
      # dependency chain.
      #
      # @since 0.9.1
      #
      class DependencyStep < Struct.new(:name,:requirement)

        #
        # Converts the dependency step to a String.
        #
        # @return [String]
        #   The gem name followed by the requirement in parenthesis.
        #
        def to_s
          "#{name} (#{requirement})"
        end

        #
        # Converts the dependency step to a Hash.
        #
        # @return [Hash{Symbol => Object}]
        #
        def to_h
          {
            name:        name,
            requirement: requirement
          }
        end

      end
    end
  end
end
