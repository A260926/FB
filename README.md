# bundler-audit

[![CI](https://github.com/rubysec/bundler-audit/actions/workflows/ruby.yml/badge.svg)](https://github.com/rubysec/bundler-audit/actions/workflows/ruby.yml)
[![Gem Version](https://badge.fury.io/rb/bundler-audit.svg)](https://badge.fury.io/rb/bundler-audit)

* [Homepage](https://github.com/rubysec/bundler-audit#readme)
* [Issues](https://github.com/rubysec/bundler-audit/issues)
* [Documentation](http://rubydoc.info/gems/bundler-audit/frames)

## Description

Patch-level verification for [bundler].

## Features

* Checks for vulnerable versions of gems in `Gemfile.lock`.
* Checks the dependency chain as it would be installed on a single
  deployment platform (see [Platform-specific auditing](#platform-specific-auditing)).
* Checks for insecure gem sources (`http://` and `git://`).
* Allows ignoring certain advisories that have been manually worked around.
* Prints advisory information.
* Does not require a network connection.

## Synopsis

Audit a project's `Gemfile.lock`:

```
$ bundle-audit
Name: actionpack
Version: 3.2.10
Advisory: OSVDB-91452
Criticality: Medium
URL: http://www.osvdb.org/show/osvdb/91452
Title: XSS vulnerability in sanitize_css in Action Pack
Solution: update to ~> 2.3.18, ~> 3.1.12, >= 3.2.13

Name: actionpack
Version: 3.2.10
Advisory: OSVDB-91454
Criticality: Medium
URL: http://osvdb.org/show/osvdb/91454
Title: XSS Vulnerability in the `sanitize` helper of Ruby on Rails
Solution: update to ~> 2.3.18, ~> 3.1.12, >= 3.2.13

Name: actionpack
Version: 3.2.10
Advisory: OSVDB-89026
Criticality: High
URL: http://osvdb.org/show/osvdb/89026
Title: Ruby on Rails params_parser.rb Action Pack Type Casting Parameter Parsing Remote Code Execution
Solution: update to ~> 2.3.15, ~> 3.0.19, ~> 3.1.10, >= 3.2.11

Name: activerecord
Version: 3.2.10
Advisory: OSVDB-91453
Criticality: High
URL: http://osvdb.org/show/osvdb/91453
Title: Symbol DoS vulnerability in Active Record
Solution: update to ~> 2.3.18, ~> 3.1.12, >= 3.2.13

Name: activerecord
Version: 3.2.10
Advisory: OSVDB-90072
Criticality: Medium
URL: http://direct.osvdb.org/show/osvdb/90072
Title: Ruby on Rails Active Record attr_protected Method Bypass
Solution: update to ~> 2.3.17, ~> 3.1.11, >= 3.2.12

Name: activerecord
Version: 3.2.10
Advisory: OSVDB-89025
Criticality: High
URL: http://osvdb.org/show/osvdb/89025
Title: Ruby on Rails Active Record JSON Parameter Parsing Query Bypass
Solution: update to ~> 2.3.16, ~> 3.0.19, ~> 3.1.10, >= 3.2.11

Name: activesupport
Version: 3.2.10
Advisory: OSVDB-91451
Criticality: High
URL: http://www.osvdb.org/show/osvdb/91451
Title: XML Parsing Vulnerability affecting JRuby users
Solution: update to ~> 3.1.12, >= 3.2.13

Unpatched versions found!
```

Update the [ruby-advisory-db] that `bundle audit` uses:

```
$ bundle-audit update
Updating ruby-advisory-db ...
remote: Counting objects: 44, done.
remote: Compressing objects: 100% (24/24), done.
remote: Total 39 (delta 19), reused 29 (delta 10)
Unpacking objects: 100% (39/39), done.
From https://github.com/rubysec/ruby-advisory-db
 * branch            master     -> FETCH_HEAD
Updating 5f8225e..328ca86
Fast-forward
 CONTRIBUTORS.md                    |  1 +
 gems/actionmailer/OSVDB-98629.yml  | 17 +++++++++++++++++
 gems/cocaine/OSVDB-98835.yml       | 15 +++++++++++++++
 gems/fog-dragonfly/OSVDB-96798.yml | 13 +++++++++++++
 gems/sounder/OSVDB-96278.yml       | 13 +++++++++++++
 gems/wicked/OSVDB-98270.yml        | 14 ++++++++++++++
 6 files changed, 73 insertions(+)
 create mode 100644 gems/actionmailer/OSVDB-98629.yml
 create mode 100644 gems/cocaine/OSVDB-98835.yml
 create mode 100644 gems/fog-dragonfly/OSVDB-96798.yml
 create mode 100644 gems/sounder/OSVDB-96278.yml
 create mode 100644 gems/wicked/OSVDB-98270.yml
ruby-advisory-db: 64 advisories
```

Update the [ruby-advisory-db] and check `Gemfile.lock` (useful for CI runs):

```shell
$ bundle-audit check --update
```

Checking the `Gemfile.lock` without updating the [ruby-advisory-db]:

```shell
$ bundle-audit check --no-update
```

Ignore specific advisories:

```shell
$ bundle-audit check --ignore OSVDB-108664
```

Checking a custom `Gemfile.lock` file:

```shell
$ bundle-audit check --gemfile-lock Gemfile.custom.lock
```

Output the audit's results in JSON:

```shell
$ bundle-audit check --format json
```

Output the audit's results in JSON, to a file:

```shell
$ bundle-audit check --format json --output bundle-audit.json
```

## Platform-specific auditing

A `Gemfile.lock` that is shared between deployment platforms can lock both a
platform-specific build and a generic (`ruby`) build of the same gem, and the
two builds may pull in different versions of the next dependency level. The
whole-lockfile audit above reports every locked spec, so it cannot say
whether the gems that would actually be installed on a given platform are
affected.

`Bundler::Audit::PlatformScanner` is a read-only entry point that answers
exactly that, using only the lockfile and the local advisory database:

```ruby
require 'bundler/audit/platform_scanner'

scanner = Bundler::Audit::PlatformScanner.new
report  = scanner.report('x86_64-linux')

report.resolved_specs.each do |spec|
  puts "#{spec.full_name}"
end

report.unpatched_gems.each do |result|
  puts "#{result.gem.full_name} is affected by #{result.advisory.id}"
  puts "  pulled in via: #{result.path.map(&:to_s).join(' -> ')}"
end

report.unresolved_dependencies.each do |result|
  puts "could not resolve: #{result}"
end
```

The scanner walks the dependency chain starting from the application's
locked entry dependencies (the `DEPENDENCIES` section, or a subset passed
via `:dependencies`) and resolves each dependency against the specs Bundler
has already locked:

* when a locked build matches the target platform it is selected,
* otherwise the compatible generic (`ruby`) build is used,
* when no locked spec is usable, or the remaining candidates cannot be told
  apart, the branch is kept as an unresolved result naming the constraint at
  which the walk stopped (`report.unresolved?`) - no version is picked
  arbitrarily.

Shared dependencies and cycles in the graph are converged: each affected
spec is reported once, with the shortest dependency path, and equally short
paths are tie-broken by a stable order, so reordering the locked specs does
not change the conclusions. The `:ignore` option and the `.bundler-audit.yml`
configuration file are honored exactly like in the whole-lockfile audit.

## Rake Tasks

Bundler-audit provides `rake` tasks for checking the code and for updating
its vulnerability database.

Simply add the following code to the `Rakefile`:

```ruby
require 'bundler/audit/task'
Bundler::Audit::Task.new
```

The following `rake` tasks will then become available:

```
$ rake -T
rake bundle:audit
rake bundle:audit:update
```

## Configuration File

bundler-audit also supports a per-project configuration file:

`.bundler-audit.yml`:

```yaml
---
ignore:
  - CVE-YYYY-XXXX
  - ...
```

* `ignore:` \[Array\<String\>\] - A list of advisory IDs to ignore.

You can provide a path to a config file using the `--config` flag:

```shell
$ bundle-audit check --config bundler-audit.custom.yaml
```

## Requirements

* [git]
* [ruby] >= 2.0.0
* [rubygems] >= 1.8
* [thor] ~> 1.0
* [bundler] >= 1.2.0

## Install

```shell
$ [sudo] gem install bundler-audit
```

### Git

* Debian / Ubuntu:

```shell
$ sudo apt install git
```

* RedHat / Fedora:

```shell
$ sudo dnf install git
```

* Alpine Linux:

```shell
$ apk add git
```

* macOS:

```shell
$ brew install git
```

## Contributing

1. https://github.com/rubysec/bundler-audit/fork
2. `git clone YOUR_FORK_URI`
3. `cd bundler-audit/`
4. `bundle install`
5. `bundle exec rake spec`
6. `git checkout -b YOUR_FEATURE`
7. Make your changes
8. `bundle exec rake spec`
9. `git commit -a`
10. `git push origin YOUR_FEATURE`

## Policy on Generative AI Contributions

To safeguard project security and respect our maintainers' volunteer time, a human-in-the-loop is strictly required for all submissions. While AI tools are permitted as assistants, contributors must personally review, understand, and take full responsibility for their work. Any contributions that appear to be unreviewed machine output will be closed immediately, and repeat offenders will be banned from the project and reported.


## License

Copyright (c) 2013-2026 Hal Brodigan (postmodern.mod3 at gmail.com)

bundler-audit is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

bundler-audit is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with bundler-audit.  If not, see <https://www.gnu.org/licenses/>.

[git]: https://git-scm.com
[ruby]: https://ruby-lang.org
[rubygems]: https://rubygems.org
[thor]: http://whatisthor.com/
[bundler]: https://bundler.io

[OSVDB]: http://osvdb.org/
[ruby-advisory-db]: https://github.com/rubysec/ruby-advisory-db
