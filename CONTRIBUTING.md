# Contributing to Player

Thanks for helping. Bug reports, feature ideas and pull requests are all welcome.

## Issues

- **Bugs and feature requests:** use the [issue forms](https://github.com/406labs/player/issues/new/choose). Search first in case someone has already reported it.
- **Questions and ideas that aren't ready to be a request:** start a [discussion](https://github.com/406labs/player/discussions).
- **Security problems:** report them privately, as described in the [security policy](SECURITY.md). Never in a public issue.

## Building and testing

[Development](docs/development.md) explains how to build Player from source and how the release workflow tests it. The [desktop guide](src/desktop/README.md) lists the dependencies and the tests for each platform.

Before you open a pull request, build Player and run the tests on at least one platform:

```sh
cmake -S . -B .build/desktop -DCMAKE_BUILD_TYPE=Release
cmake --build .build/desktop --parallel 3
ctest --test-dir .build/desktop --output-on-failure
```

The pull request then runs the full build on macOS, Windows and Linux, on x64 and ARM64.

## Pull requests

- Keep each pull request to one change, and link the issue it fixes with `Fixes #123`.
- Start the description with the problem, as the user sees it.
- **Change:** what you changed and why.
- **Validation:** what you ran, what you checked by hand, and what you didn't test.
- Add or update a test when you change behavior.
- Update the docs when you change something a user or contributor would notice.

## License

Player is licensed under the [GNU General Public License v3.0](LICENSE). By contributing, you agree that your contribution is licensed under the same terms.

Everyone taking part follows the [code of conduct](CODE_OF_CONDUCT.md).
