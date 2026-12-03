# Contributing

For general bugs, include the commit, Windows version, endpoint type, and
configuration. Use the [security policy](SECURITY.md) for vulnerabilities.
Sanitize diagnostics and use synthetic audio when attaching a reproduction.

Build Debug and Release with [the documented MSBuild commands](README.md#build-on-windows).
Include regression coverage for behavior changes. Keep patches focused and
preserve the existing copyright notices in sample-derived driver sources.
Check your staged diff for local paths, private credentials, generated binaries,
and recordings. A GitHub noreply address can keep a personal email out of Git.

Project contributions follow [the project's license](LICENSE). Changes to the
Microsoft sample-derived source follow its [MS-PL terms](third_party/windows-driver-samples/LICENSE).
