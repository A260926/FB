require 'bundler/audit/scanner'
require 'fileutils'
require 'tmpdir'

Dir.mktmpdir('advisory-fixture') do |root|
  Dir.chdir(root) do
    File.write('Gemfile', "source 'https://example.invalid'\n")
    File.write('Gemfile.lock', <<~LOCKFILE)
      GEM
        remote: https://example.invalid/
        specs:
          demo-audit-package (1.0.0)

      PLATFORMS
        ruby

      DEPENDENCIES
        demo-audit-package

    LOCKFILE
    FileUtils.mkdir_p('advisories/gems/demo-audit-package')
    File.write('advisories/gems/demo-audit-package/DEMO-001.yml', <<~ADVISORY)
      title: Local demonstration advisory
      cve: "2999-0001"
      description: Synthetic fixture
      date: 2020-01-01
      patched_versions:
        - ">= 2.0.0"
    ADVISORY
    database = Bundler::Audit::Database.new(File.join(root, 'advisories'))
    scanner = Bundler::Audit::Scanner.new(root, 'Gemfile.lock', database)
    results = scanner.scan_specs.to_a
    raise 'unexpected advisory result' unless results.size == 1 && results.first.advisory.id == 'DEMO-001'
    raise 'ignores no longer apply' unless scanner.scan_specs(ignore: ['CVE-2999-0001']).to_a.empty?
    puts 'BASELINE_BUNDLER advisory=DEMO-001 ignore=ok'
  end
end
