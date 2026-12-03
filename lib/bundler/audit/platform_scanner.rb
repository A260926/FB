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
require 'bundler/audit/results/dependency_step'
require 'bundler/audit/results/platform_unpatched_gem'
require 'bundler/audit/results/unresolved_dependency'
require 'bundler/lockfile_parser'

require 'set'

module Bundler
  module Audit
    #
    # Scans a `Gemfile.lock` as it would be installed on a single deployment
    # platform.
    #
    # Unlike {Scanner}, which audits every locked spec, the PlatformScanner
    # walks the dependency chain starting from the application's locked entry
    # dependencies (the `DEPENDENCIES` section of the lockfile) and resolves
    # each dependency against the specs Bundler has already resolved, using
    # platform compatibility and version constraints:
    #
    # * when a locked build matches the target platform it is selected,
    # * otherwise the compatible generic (`ruby`) build is used,
    # * when no locked spec is usable - or the remaining candidates cannot
    #   be told apart - the branch is kept as an
    #   {Results::UnresolvedDependency unresolved} result naming the
    #   constraint at which the walk stopped. No version is picked
    #   arbitrarily.
    #
    # The dependency graph may be shared and may contain cycles. Each
    # affected spec is reported only once, with the shortest dependency path
    # found; equally short paths are tie-broken by a stable (lexicographic)
    # order, so the conclusions do not change when the locked specs are
    # listed in a different order.
    #
    # The scanner is read-only: it only reads the lockfile and the local
    # advisory {Database}; it never installs gems, updates the lockfile or
    # fetches remote advisory data.
    #
    # @since 0.9.1
    #
    class PlatformScanner

      # The advisory database.
      #
      # @return [Database]
      attr_reader :database

      # Project root directory
      attr_reader :root

      # The parsed `Gemfile.lock` from the project.
      #
      # @return [Bundler::LockfileParser]
      attr_reader :lockfile

      # The configuration loaded from the `.bundler-audit.yml` file from the
      # project.
      #
      # @return [Configuration]
      attr_reader :config

      #
      # Initializes a platform scanner.
      #
      # @param [String] root
      #   The path to the project root.
      #
      # @param [String] gemfile_lock
      #   Alternative name for the `Gemfile.lock` file.
      #
      # @param [Database] database
      #   The local advisory database to scan against.
      #
      # @param [String] config_dot_file
      #   The file name of the bundler-audit config file.
      #
      # @raise [Bundler::GemfileLockNotFound]
      #   The `gemfile_lock` file could not be found within the `root`
      #   directory.
      #
      def initialize(root=Dir.pwd,gemfile_lock='Gemfile.lock',database=Database.new,config_dot_file='.bundler-audit.yml')
        @root     = File.expand_path(root)
        @database = database

        gemfile_lock_path = File.join(@root,gemfile_lock)

        unless File.file?(gemfile_lock_path)
          raise(Bundler::GemfileLockNotFound,"Could not find #{gemfile_lock.inspect} in #{@root.inspect}")
        end

        @lockfile = LockfileParser.new(File.read(gemfile_lock_path))

        config_dot_file_full_path = File.absolute_path(config_dot_file, @root)

        @config = if File.exist?(config_dot_file_full_path)
                    Configuration.load(config_dot_file_full_path)
                  else
                    Configuration.new
                  end
      end

      #
      # The outcome of resolving one dependency against the locked specs.
      # Either `spec` is set, or `reason`/`details` explain why no single
      # locked spec could be selected.
      #
      # @api private
      #
      Outcome = Struct.new(:spec,:reason,:details)

      #
      # The resolved dependency chain for a single platform.
      #
      class Resolution
        include Enumerable

        # The platform the dependency chain was resolved for.
        #
        # @return [Gem::Platform]
        attr_reader :platform

        # The dependency branches that could not be resolved.
        #
        # @return [Array<Results::UnresolvedDependency>]
        attr_reader :unresolved

        #
        # Initializes the resolution.
        #
        # @param [Gem::Platform] platform
        #
        def initialize(platform)
          @platform   = platform
          @entries    = []
          @unresolved = []
        end

        #
        # Records a resolved spec and the dependency path that selected it.
        #
        # @param [Bundler::LazySpecification] spec
        #
        # @param [Array<Results::DependencyStep>] path
        #
        def add(spec,path)
          @entries << [spec,path]
        end

        #
        # The resolved specs, in the order they were discovered.
        #
        # @return [Array<Bundler::LazySpecification>]
        #
        def specs
          @entries.map(&:first)
        end

        #
        # Enumerates over each resolved spec and its dependency path.
        #
        # @yield [spec, path]
        #
        # @yieldparam [Bundler::LazySpecification] spec
        #
        # @yieldparam [Array<Results::DependencyStep>] path
        #
        # @return [Enumerator]
        #
        def each(&block)
          return enum_for(__method__) unless block_given?

          @entries.each do |spec,path|
            yield spec, path
          end
        end

      end

      #
      # Resolves the dependency chain for the given platform.
      #
      # @param [String, Gem::Platform] platform
      #   The deployment platform to resolve for (ex: `"x86_64-linux"`).
      #
      # @param [Hash] options
      #   Additional options.
      #
      # @option options [Array<String, Symbol, Gem::Dependency>] :dependencies
      #   The application's locked entry dependencies to start the walk from.
      #   Defaults to every dependency in the `DEPENDENCIES` section of the
      #   lockfile. Names that are not listed in the `DEPENDENCIES` section
      #   are walked with a `>= 0` requirement.
      #
      # @return [Resolution]
      #   The resolved specs with their dependency paths, and the unresolved
      #   branches.
      #
      def resolve(platform,options={})
        target = Gem::Platform.new(platform.to_s)
        index  = index_specs
        memo   = {}

        resolution = Resolution.new(target)
        visited    = {}
        queue      = root_dependencies(options[:dependencies]).map do |dependency|
          [dependency,[]]
        end

        until queue.empty?
          dependency, path = queue.shift

          outcome = memo[[dependency.name,dependency.requirement.to_s]] ||= resolve_dependency(dependency,index,target)

          step      = Results::DependencyStep.new(dependency.name,dependency.requirement.to_s)
          step_path = path + [step]

          if outcome.spec
            key = spec_key(outcome.spec)
            next if visited[key]

            visited[key] = true

            resolution.add(outcome.spec,step_path)

            sorted_dependencies(outcome.spec).each do |child|
              queue << [child,step_path]
            end
          else
            resolution.unresolved << Results::UnresolvedDependency.new(
              step_path, outcome.reason, target, outcome.details
            )
          end
        end

        return resolution
      end

      #
      # Scans the dependency chain for the given platform for unpatched gems.
      #
      # @param [String, Gem::Platform] platform
      #   The deployment platform to scan (ex: `"x86_64-linux"`).
      #
      # @param [Hash] options
      #   Additional options.
      #
      # @option options [Array<String, Symbol, Gem::Dependency>] :dependencies
      #   The application's locked entry dependencies to start the walk from.
      #
      # @option options [Array<String>] :ignore
      #   The advisories to ignore.
      #
      # @yield [result]
      #   The given block will be passed each result of the scan.
      #
      # @yieldparam [Results::PlatformUnpatchedGem, Results::UnresolvedDependency] result
      #   A result from the scan.
      #
      # @return [Enumerator]
      #   If no block is given, an Enumerator will be returned.
      #
      def scan(platform,options={})
        return enum_for(__method__,platform,options) unless block_given?

        each_result(resolve(platform,options),options) do |result|
          yield result
        end

        return self
      end

      #
      # Performs a {#scan} for the given platform and collects the results
      # into a {PlatformReport report}.
      #
      # @param [String, Gem::Platform] platform
      #   The deployment platform to scan (ex: `"x86_64-linux"`).
      #
      # @param [Hash] options
      #   Additional options.
      #
      # @option options [Array<String, Symbol, Gem::Dependency>] :dependencies
      #   The application's locked entry dependencies to start the walk from.
      #
      # @option options [Array<String>] :ignore
      #   The advisories to ignore.
      #
      # @yield [result]
      #   The given block will be passed each result of the scan.
      #
      # @yieldparam [Results::PlatformUnpatchedGem, Results::UnresolvedDependency] result
      #   A result from the scan.
      #
      # @return [PlatformReport]
      #
      def report(platform,options={})
        resolution = resolve(platform,options)

        report = PlatformReport.new(
          resolution.platform,
          resolved_specs: sort_specs(resolution.specs)
        )

        each_result(resolution,options) do |result|
          report << result
          yield result if block_given?
        end

        return report
      end

      private

      #
      # Checks each resolved spec against the local advisory database and
      # yields the results in a stable order: unpatched gems first, then the
      # unresolved branches.
      #
      # @param [Resolution] resolution
      #
      # @param [Hash] options
      #
      # @option options [Array<String>] :ignore
      #   The advisories to ignore.
      #
      # @yield [result]
      #
      # @yieldparam [Results::PlatformUnpatchedGem, Results::UnresolvedDependency] result
      #
      def each_result(resolution,options)
        ignore = if options[:ignore]
                   Set.new(options[:ignore])
                 else
                   config.ignore
                 end

        unpatched = []

        resolution.each do |spec,path|
          @database.check_gem(spec) do |advisory|
            is_ignored = ignore.intersect?(advisory.identifiers.to_set)
            next if is_ignored

            unpatched << Results::PlatformUnpatchedGem.new(spec,advisory,path)
          end
        end

        sort_unpatched(unpatched).each { |result| yield result }
        sort_unresolved(resolution.unresolved).each { |result| yield result }
      end

      #
      # Indexes the locked specs by gem name.
      #
      # @return [Hash{String => Array<Bundler::LazySpecification>}]
      #
      def index_specs
        index = Hash.new { |hash,name| hash[name] = [] }

        @lockfile.specs.each do |spec|
          index[spec.name] << spec
        end

        return index
      end

      #
      # The application's locked entry dependencies to start the walk from,
      # in a stable order that does not depend on their order within the
      # lockfile.
      #
      # @param [Array<String, Symbol, Gem::Dependency>, nil] filter
      #
      # @return [Array<Gem::Dependency>]
      #
      def root_dependencies(filter)
        locked = @lockfile.dependencies

        roots = case filter
                when nil
                  locked.values
                else
                  Array(filter).map do |entry|
                    case entry
                    when Gem::Dependency
                      entry
                    when String, Symbol
                      locked[entry.to_s] || Gem::Dependency.new(entry.to_s,'>= 0')
                    else
                      raise(ArgumentError,"unsupported dependency: #{entry.inspect}")
                    end
                  end
                end

        roots.sort_by { |dependency| [dependency.name,dependency.requirement.to_s] }
      end

      #
      # Resolves a single dependency against the locked specs, preferring
      # builds that match the target platform over the compatible generic
      # (`ruby`) builds.
      #
      # @param [Gem::Dependency] dependency
      #
      # @param [Hash{String => Array<Bundler::LazySpecification>}] index
      #
      # @param [Gem::Platform] target
      #
      # @return [Outcome]
      #
      def resolve_dependency(dependency,index,target)
        requirement = dependency.requirement
        locked      = index[dependency.name]

        if locked.empty?
          return Outcome.new(nil,:not_locked,{})
        end

        compatible = locked.select do |spec|
          platform_compatible?(spec.platform,target)
        end

        if compatible.empty?
          return Outcome.new(nil,:no_matching_platform,{
            locked_platforms: locked.map { |spec| spec.platform.to_s }.uniq.sort
          })
        end

        specific = compatible.reject { |spec| generic_platform?(spec.platform) }
        pool     = specific.empty? ? compatible : specific

        satisfying = pool.select do |spec|
          requirement.satisfied_by?(spec.version)
        end

        if satisfying.empty?
          return Outcome.new(nil,:version_conflict,{
            locked_versions: pool.map { |spec| spec.version.to_s }.uniq.sort
          })
        end

        satisfying = satisfying.sort_by do |spec|
          [spec.version.to_s,spec.platform.to_s]
        end

        signatures = satisfying.map { |spec| spec_signature(spec) }.uniq

        if signatures.length > 1
          return Outcome.new(nil,:ambiguous,{
            candidates: satisfying.map(&:full_name).sort
          })
        end

        return Outcome.new(satisfying.first)
      end

      #
      # Determines whether a locked spec's platform can be used on the
      # target platform. Generic (`ruby`) builds are compatible with every
      # platform.
      #
      # @param [Gem::Platform] spec_platform
      #
      # @param [Gem::Platform] target
      #
      # @return [Boolean]
      #
      def platform_compatible?(spec_platform,target)
        return true if generic_platform?(spec_platform)

        (spec_platform == target) || !!(target =~ spec_platform)
      end

      #
      # Determines whether the platform is the generic `ruby` platform.
      #
      # @param [Gem::Platform] platform
      #
      # @return [Boolean]
      #
      def generic_platform?(platform)
        platform == Gem::Platform::RUBY
      end

      #
      # A comparable signature identifying the resolved contents of a spec.
      # Two locked specs with different signatures cannot be told apart
      # without arbitrarily picking one of them.
      #
      # @param [Bundler::LazySpecification] spec
      #
      # @return [Array]
      #
      def spec_signature(spec)
        [
          spec.version.to_s,
          spec.dependencies.map { |dependency|
            "#{dependency.name} #{dependency.requirement}"
          }.sort
        ]
      end

      #
      # The identity key of a resolved spec, used to converge shared
      # dependencies and to stop at cycles.
      #
      # @param [Bundler::LazySpecification] spec
      #
      # @return [Array(String, String, String)]
      #
      def spec_key(spec)
        [spec.name,spec.version.to_s,spec.platform.to_s]
      end

      #
      # The dependencies of a spec in a stable order, so that equally short
      # dependency paths are tie-broken lexicographically regardless of the
      # order of the locked specs.
      #
      # @param [Bundler::LazySpecification] spec
      #
      # @return [Array<Bundler::Dependency>]
      #
      def sorted_dependencies(spec)
        spec.dependencies.sort_by do |dependency|
          [dependency.name,dependency.requirement.to_s]
        end
      end

      #
      # Sorts specs by name, version and platform.
      #
      # @param [Array<Bundler::LazySpecification>] specs
      #
      # @return [Array<Bundler::LazySpecification>]
      #
      def sort_specs(specs)
        specs.sort_by { |spec| [spec.name,spec.version,spec.platform.to_s] }
      end

      #
      # Sorts unpatched gem results into a stable order.
      #
      # @param [Array<Results::PlatformUnpatchedGem>] results
      #
      # @return [Array<Results::PlatformUnpatchedGem>]
      #
      def sort_unpatched(results)
        results.sort_by do |result|
          [
            result.gem.name,
            result.gem.version,
            result.gem.platform.to_s,
            result.advisory.id
          ]
        end
      end

      #
      # Sorts unresolved dependency results into a stable order.
      #
      # @param [Array<Results::UnresolvedDependency>] results
      #
      # @return [Array<Results::UnresolvedDependency>]
      #
      def sort_unresolved(results)
        results.sort_by do |result|
          result.path.map { |step| [step.name,step.requirement] } +
            [[result.reason.to_s]]
        end
      end

    end
  end
end
