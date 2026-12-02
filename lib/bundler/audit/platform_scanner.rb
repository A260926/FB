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

require 'bundler'
require 'bundler/audit/configuration'
require 'bundler/audit/database'
require 'bundler/audit/platform_report'
require 'bundler/audit/results/platform_unpatched_gem'
require 'bundler/audit/results/unresolved_dependency'
require 'bundler/lockfile_parser'

require 'set'

module Bundler
  module Audit
    #
    # Resolves a locked dependency graph for one deployment platform and scans
    # the resolved specifications for advisories.
    #
    # A `Gemfile.lock` may contain several locked builds of the same gem
    # (for example `demo (1.0.0)`, `demo (1.0.0-x86_64-linux)` and
    # `demo (1.0.0-x86_64-darwin)`). Those builds may declare different
    # dependencies, so which advisories apply depends on the platform the
    # application is deployed to. {PlatformScanner} follows the graph using
    # Bundler's locked specifications, platform compatibility rules and gem
    # version requirements, and only reports the specifications that would
    # actually be used on the selected platform.
    #
    # Unlike {Scanner}, this class never reports or resolves a gem version
    # that is not locked in the `Gemfile.lock`. If a dependency cannot be
    # resolved unambiguously, the branch is reported as unresolved together
    # with the constraint that stopped it.
    #
    # @since 0.10.0
    #
    class PlatformScanner

      #
      # Raised when the requested platform is not a usable platform name.
      #
      class InvalidPlatform < ArgumentError
      end

      #
      # Raised when an entry dependency is not present in the lockfile.
      #
      class InvalidEntry < ArgumentError
      end

      # The advisory database.
      #
      # @return [Database]
      attr_reader :database

      # Project root directory.
      #
      # @return [String]
      attr_reader :root

      # The deployment platform.
      #
      # @return [Gem::Platform, String]
      attr_reader :platform

      # The parsed `Gemfile.lock`.
      #
      # @return [Bundler::LockfileParser]
      attr_reader :lockfile

      # The configuration loaded from `.bundler-audit.yml`.
      #
      # @return [Configuration]
      attr_reader :config

      # The entry dependencies that were scanned.
      #
      # @return [Array<Bundler::Dependency, Gem::Dependency>]
      attr_reader :entries

      #
      # Initializes a platform scanner.
      #
      # @param [String, Gem::Platform] platform
      #   The platform to resolve the lockfile for.
      #
      # @param [String] root
      #   The path to the project root.
      #
      # @param [String] gemfile_lock
      #   Alternative name for the `Gemfile.lock` file.
      #
      # @param [Database] database
      #   The advisory database to scan against.
      #
      # @param [String] config_dot_file
      #   The file name of the bundler-audit config file.
      #
      # @param [Array<String, Gem::Dependency>] entries
      #   The entry dependencies to start from. Defaults to every dependency
      #   in the lockfile's `DEPENDENCIES` section.
      #
      # @raise [InvalidPlatform]
      #   The given platform could not be parsed.
      #
      # @raise [InvalidEntry]
      #   One of the given entry dependencies is not locked in the lockfile.
      #
      # @raise [Bundler::GemfileLockNotFound]
      #   The `gemfile_lock` file could not be found within `root`.
      #
      def initialize(platform, root=Dir.pwd, gemfile_lock='Gemfile.lock',
                     database=Database.new, config_dot_file='.bundler-audit.yml',
                     entries=nil)
        @root     = File.expand_path(root)
        @database = database

        gemfile_lock    ||= 'Gemfile.lock'
        config_dot_file ||= '.bundler-audit.yml'

        gemfile_lock_path = File.join(@root,gemfile_lock)

        unless File.file?(gemfile_lock_path)
          raise(Bundler::GemfileLockNotFound,"Could not find #{gemfile_lock.inspect} in #{@root.inspect}")
        end

        @lockfile = Dir.chdir(@root) do
                      LockfileParser.new(File.read(gemfile_lock_path))
                    end
        @platform = parse_platform(platform)

        config_dot_file_full_path = File.absolute_path(config_dot_file, @root)

        @config = if File.exist?(config_dot_file_full_path)
                    Configuration.load(config_dot_file_full_path)
                  else
                    Configuration.new
                  end

        @specs_by_name = {}

        @lockfile.specs.each do |spec|
          (@specs_by_name[spec.name] ||= []) << spec
        end

        @specs_by_name.each_value do |specs|
          specs.sort_by! { |spec| spec_sort_key(spec) }
        end

        @entries = resolve_entries(entries)
      end

      #
      # The deployment platform as a String.
      #
      # @return [String]
      #
      def platform_name
        @platform.to_s
      end

      #
      # Preforms a {#scan} and collects the results into a {PlatformReport}.
      #
      # @param [Hash] options
      #   Additional options.
      #
      # @option options [Array<String>] :ignore
      #   The advisories to ignore.
      #
      # @yield [result]
      #   The given block will be passed the results of the scan.
      #
      # @yieldparam [Results::PlatformUnpatchedGem, Results::UnresolvedDependency] result
      #
      # @return [PlatformReport]
      #
      def report(options={})
        report = PlatformReport.new(platform_name)

        scan(options) do |result|
          report << result
          yield result if block_given?
        end

        return report
      end

      #
      # Resolves the locked dependency graph for the platform and yields the
      # advisories and unresolved branches that affect it.
      #
      # Each physical locked specification is reported at most once per
      # advisory, using the shortest dependency path that reaches it. Paths
      # of equal length are ordered lexicographically, independently of the
      # order of the specs in the lockfile.
      #
      # @param [Hash] options
      #   Additional options.
      #
      # @option options [Array<String>] :ignore
      #   The advisories to ignore.
      #
      # @yield [result]
      #   The given block will be passed the results of the scan.
      #
      # @yieldparam [Results::PlatformUnpatchedGem, Results::UnresolvedDependency] result
      #
      # @return [Enumerator]
      #   If no block is given, an Enumerator will be returned.
      #
      def scan(options={})
        return enum_for(__method__,options) unless block_given?

        ignore = if options[:ignore]
                   Set.new(options[:ignore])
                 else
                   @config.ignore
                 end

        best_paths, unresolved = resolve_graph

        results = []

        best_paths.each do |spec_key,path|
          spec = path.last

          @database.check_gem(spec) do |advisory|
            next if ignore.intersect?(advisory.identifiers.to_set)

            results << Results::PlatformUnpatchedGem.new(
              spec, advisory, path, platform_name
            )
          end
        end
        unresolved.each_value do |branch|
          results << Results::UnresolvedDependency.new(
            platform:    platform_name,
            parent:      branch[:parent],
            name:        branch[:dependency].name,
            requirement: branch[:dependency].requirement,
            reason:      branch[:failure].message,
            reason_code: branch[:failure].code,
            path:        branch[:path],
            candidates:  branch[:failure].candidates
          )
        end

        results.sort_by! { |result| result_sort_key(result) }

        results.each { |result| yield result }

        return self
      end

      private

      # A failed attempt to select a locked specification.
      #
      # @!attribute code
      #   @return [Symbol] the kind of failure.
      #
      # @!attribute message
      #   @return [String] a human readable explanation.
      #
      # @!attribute candidates
      #   @return [Array<Bundler::LazySpecification>] the specs that were considered.
      #
      Failure = Struct.new(:code, :message, :candidates)

      #
      # Parses and validates the deployment platform.
      #
      # @param [String, Gem::Platform] platform
      #
      # @return [Gem::Platform, String]
      #
      def parse_platform(platform)
        case platform
        when nil, ''
          raise(InvalidPlatform,"no deployment platform was given")
        when Gem::Platform
          platform
        else
          name = platform.to_s

          if name.strip.empty?
            raise(InvalidPlatform,"no deployment platform was given")
          end

          parsed = Gem::Platform.new(name)

          if parsed.kind_of?(Gem::Platform) && parsed.os == 'unknown'
            raise(InvalidPlatform,"unknown deployment platform: #{name.inspect}")
          end

          parsed
        end
      end

      #
      # Normalizes the entry dependencies.
      #
      # @param [Array<String, Gem::Dependency>, nil] entries
      #
      # @return [Array<Gem::Dependency>]
      #
      def resolve_entries(entries)
        resolved = if entries.nil? || entries.empty?
                     lockfile_dependencies
                   else
                     entries.map { |entry| resolve_entry(entry) }
                   end

        resolved.uniq { |dependency| dependency_key(dependency) }.
                 sort_by { |dependency| dependency_key(dependency) }
      end

      #
      # The `DEPENDENCIES` section of the lockfile, normalized across
      # Bundler versions (which return either a Hash or an Array).
      #
      # @return [Array<Bundler::Dependency>]
      #
      def lockfile_dependencies
        dependencies = @lockfile.dependencies

        dependencies = dependencies.values if dependencies.respond_to?(:values)
        dependencies
      end

      #
      # Looks up a locked top-level dependency by name.
      #
      # @param [String] name
      #
      # @return [Bundler::Dependency, nil]
      #
      def lockfile_dependency(name)
        dependencies = @lockfile.dependencies

        if dependencies.respond_to?(:values)
          dependencies[name]
        else
          dependencies.find { |dependency| dependency.name == name }
        end
      end

      #
      # Resolves a single entry dependency.
      #
      # @param [String, Symbol, Gem::Dependency] entry
      #
      # @return [Gem::Dependency]
      #
      def resolve_entry(entry)
        case entry
        when Gem::Dependency
          entry
        when String, Symbol
          name = entry.to_s
          dependency = lockfile_dependency(name)

          unless dependency
            locked = lockfile_dependencies.map(&:name).sort.join(', ')

            raise(InvalidEntry,
                  "entry dependency #{name.inspect} is not locked in the Gemfile.lock" \
                  " (locked entries: #{locked})")
          end

          dependency
        else
          if entry.respond_to?(:name) && entry.respond_to?(:requirement)
            entry
          else
            raise(InvalidEntry,"invalid entry dependency: #{entry.inspect}")
          end
        end
      end

      #
      # The deterministic sorting key for a dependency.
      #
      # @param [Gem::Dependency] dependency
      #
      # @return [Array<String>]
      #
      def dependency_key(dependency)
        [dependency.name.to_s,dependency.requirement.to_s]
      end

      #
      # Resolves the complete locked dependency graph for the platform.
      #
      # @return [(Hash{String=>Array}, Hash{String=>Hash})]
      #   The shortest path for every reachable specification, and the
      #   unresolved branches.
      #
      def resolve_graph
        best_paths = {}
        unresolved = {}
        queue      = []

        @entries.each do |entry|
          spec, failure = select_spec(entry.name,entry.requirement)

          if spec
            consider_path(best_paths,queue,spec,[spec])
          else
            add_unresolved(unresolved,nil,entry,[],failure)
          end
        end

        until queue.empty?
          index = queue.each_index.min_by { |i| path_cost(queue[i][1]) }
          spec, path = queue.delete_at(index)

          key = spec_key(spec)

          # Ignore stale queue entries which have since been replaced by a
          # shorter or lexicographically smaller path.
          next unless best_paths[key] == path

          dependencies = spec.dependencies.sort_by do |dependency|
            [dependency.name.to_s,dependency.requirement.to_s]
          end

          dependencies.each do |dependency|
            next if dependency.type == :development

            child, failure = select_spec(dependency.name,dependency.requirement)

            if child
              consider_path(best_paths,queue,child,path + [child])
            else
              add_unresolved(unresolved,spec,dependency,path,failure)
            end
          end
        end

        return [best_paths,unresolved]
      end

      #
      # Adds a candidate path to the queue if it is the best path seen so far
      # for the specification.
      #
      # @param [Hash] best_paths
      # @param [Array] queue
      # @param [Bundler::LazySpecification] spec
      # @param [Array<Bundler::LazySpecification>] path
      #
      def consider_path(best_paths,queue,spec,path)
        key = spec_key(spec)
        current = best_paths[key]

        if current.nil? || (path_cost(path) <=> path_cost(current)) < 0
          best_paths[key] = path
          queue << [spec,path]
        end
      end

      #
      # Records an unresolved dependency branch, converging duplicate
      # branches onto the shortest path.
      #
      # @param [Hash] unresolved
      # @param [Bundler::LazySpecification, nil] parent
      # @param [Gem::Dependency] dependency
      # @param [Array<Bundler::LazySpecification>] path
      # @param [Failure] failure
      #
      def add_unresolved(unresolved,parent,dependency,path,failure)
        parent_key = parent ? spec_key(parent) : 'ENTRY'
        key = [parent_key,dependency.name, dependency.requirement.to_s, failure.code]

        current = unresolved[key]

        if current.nil? || (path_cost(path) <=> path_cost(current[:path])) < 0
          unresolved[key] = {
            parent:     parent,
            dependency: dependency,
            path:       path,
            failure:    failure
          }
        end
      end

      #
      # Selects the locked specification for a dependency.
      #
      # Platform-specific builds are preferred over compatible builds, which
      # are in turn preferred over a generic `ruby` build. If no locked
      # specification can be selected without guessing, a {Failure} is
      # returned instead.
      #
      # @param [String] name
      #   The dependency name.
      #
      # @param [Gem::Requirement] requirement
      #   The version requirement.
      #
      # @return [(Bundler::LazySpecification, nil), (nil, Failure)]
      #
      def select_spec(name,requirement)
        candidates = @specs_by_name[name]

        if candidates.nil? || candidates.empty?
          return [nil, Failure.new(
            :missing,
            "no locked spec named #{name.inspect}"
          )]
        end

        satisfying = candidates.select { |spec| requirement.satisfied_by?(spec.version) }

        if satisfying.empty?
          return [nil, Failure.new(
            :version,
            "no locked spec for #{name.inspect} satisfies #{requirement.to_s.inspect}" \
            " (locked: #{describe_specs(candidates)})",
            candidates
          )]
        end

        exact      = satisfying.select { |spec| exact_platform?(spec) }
        compatible = satisfying.select { |spec| compatible_platform?(spec) }
        generic    = satisfying.select { |spec| ruby_platform?(spec) }

        tiers = [exact,narrow_compatible(compatible),generic]

        tiers.each do |tier|
          next if tier.empty?

          if tier.size == 1
            return [tier.first, nil]
          end

          return [nil, Failure.new(
            :ambiguous,
            "multiple locked specs for #{name.inspect} satisfy #{requirement.to_s.inspect}" \
            " on platform #{platform_name.inspect}: #{describe_specs(tier)};" \
            " cannot determine which build would be installed",
            tier
          )]
        end

        return [nil, Failure.new(
          :platform,
          "no locked spec for #{name.inspect} satisfying #{requirement.to_s.inspect}" \
          " is compatible with platform #{platform_name.inspect}" \
          " (locked: #{describe_specs(satisfying)})",
          satisfying
        )]
      end

      #
      # Determines whether a specification is an exact platform match.
      #
      # @param [Bundler::LazySpecification] spec
      #
      # @return [Boolean]
      #
      def exact_platform?(spec)
        return false if ruby_platform?(spec) || @platform == Gem::Platform::RUBY

        Gem::Platform.new(spec.platform.to_s) == @platform
      end

      #
      # Reduces a set of compatible, non-generic specs to the most specific
      # platform matches, mirroring how Bundler ranks platform matches.
      #
      # Only a unique best match is usable; if several builds are equally
      # specific the result is ambiguous and the caller must report it as
      # unresolved rather than pick one.
      #
      # @param [Array<Bundler::LazySpecification>] specs
      #
      # @return [Array<Bundler::LazySpecification>]
      #
      def narrow_compatible(specs)
        return specs if specs.size <= 1

        specificity = lambda { |spec|
          platform = Gem::Platform.new(spec.platform.to_s)

          if defined?(Bundler::GemHelpers)
            Bundler::GemHelpers.platform_specificity_match(platform,@platform)
          else
            # A deterministic fallback: exact cpu/os/version first, then
            # builds that leave some component unspecified.
            [
              platform.os == @platform.os ? 0 : 1,
              platform.cpu == @platform.cpu ? 0 : (platform.cpu.nil? || platform.cpu == 'universal' ? 1 : 2),
              platform.version.nil? || platform.version == @platform.version ? 0 : 2
            ]
          end
        }

        ranks = specs.map { |spec| [spec,specificity[spec]] }
        best  = ranks.map(&:last).min

        ranks.select { |(_, rank)| rank == best }.map(&:first)
      end

      #
      # Determines whether a specification is a compatible platform match,
      # excluding the generic `ruby` build.
      #
      # @param [Bundler::LazySpecification] spec
      #
      # @return [Boolean]
      #
      def compatible_platform?(spec)
        return false if ruby_platform?(spec) || @platform == Gem::Platform::RUBY

        spec_platform = Gem::Platform.new(spec.platform.to_s)

        return true if spec_platform == @platform
        return true if spec_platform === @platform

        if defined?(Bundler::MatchPlatform)
          return true if Bundler::MatchPlatform.
                            platforms_match?(spec_platform,@platform)
        end

        return false
      end

      #
      # Determines whether a specification uses the generic `ruby` platform.
      #
      # @param [Bundler::LazySpecification] spec
      #
      # @return [Boolean]
      #
      def ruby_platform?(spec)
        spec.platform.nil? || spec.platform.to_s == Gem::Platform::RUBY
      end

      #
      # The deterministic identity of a locked specification.
      #
      # @param [Bundler::LazySpecification] spec
      #
      # @return [String]
      #
      def spec_key(spec)
        "#{spec.name}-#{spec.version}-#{spec_platform_name(spec)}"
      end

      #
      # The deterministic sorting key of a locked specification.
      #
      # @param [Bundler::LazySpecification] spec
      #
      # @return [Array<String>]
      #
      def spec_sort_key(spec)
        [spec.name.to_s,sorted_version(spec.version),spec_platform_name(spec)]
      end

      #
      # Sort versions numerically when possible, falling back to their String
      # representation.
      #
      # @param [Gem::Version] version
      #
      # @return [Array]
      #
      def sorted_version(version)
        version.kind_of?(Gem::Version) ? version : Gem::Version.new(version.to_s)
      end

      #
      # The display name of a specification's platform.
      #
      # @param [Bundler::LazySpecification] spec
      #
      # @return [String]
      #
      def spec_platform_name(spec)
        ruby_platform?(spec) ? Gem::Platform::RUBY : spec.platform.to_s
      end

      #
      # A human readable label for a specification.
      #
      # @param [Bundler::LazySpecification] spec
      #
      # @return [String]
      #
      def spec_label(spec)
        "#{spec.name} (#{spec.version}-#{spec_platform_name(spec)})"
      end

      #
      # Describes a list of specifications in a stable order.
      #
      # @param [Array<Bundler::LazySpecification>] specs
      #
      # @return [String]
      #
      def describe_specs(specs)
        specs.sort_by { |spec| spec_sort_key(spec) }.
              map { |spec| spec_label(spec) }.
              join(', ')
      end

      #
      # The cost of a dependency path.
      #
      # Shorter paths always win. Paths of the same length are ordered by
      # their spec keys, which do not depend on the order of the specs in
      # the lockfile.
      #
      # @param [Array<Bundler::LazySpecification>] path
      #
      # @return [Array]
      #
      def path_cost(path)
        [path.length,path.map { |spec| spec_key(spec) }]
      end

      #
      # The deterministic ordering key for a result.
      #
      # @param [Results::PlatformUnpatchedGem, Results::UnresolvedDependency] result
      #
      # @return [Array]
      #
      def result_sort_key(result)
        case result
        when Results::PlatformUnpatchedGem
          [0,result.gem.name.to_s,sorted_version(result.gem.version),
           spec_platform_name(result.gem),result.advisory.id.to_s]
        when Results::UnresolvedDependency
          [1,result.name.to_s,result.requirement.to_s,result.reason.to_s,
           result.path.map { |spec| spec_key(spec) }]
        else
          [2,result.to_s]
        end
      end

    end
  end
end
