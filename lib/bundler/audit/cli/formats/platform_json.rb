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
require 'json'
require 'bundler/audit/results/platform_unpatched_gem'
require 'bundler/audit/results/unresolved_dependency'

module Bundler
  module Audit
    class CLI < ::Thor
      module Formats
        #
        # The JSON output format for {PlatformReport platform reports}.
        #
        # @since 0.10.0
        #
        module PlatformJSON
          #
          # Outputs the platform report as JSON.
          #
          # @param [PlatformReport] report
          #
          # @param [IO, File] output
          #
          def print_report(report,output=$stdout)
            hash = report.to_h

            if output.tty?
              output.puts(::JSON.pretty_generate(hash))
            else
              output.write(::JSON.generate(hash))
            end
          end
        end

        Formats.register :platform_json, PlatformJSON
      end
    end
  end
end
