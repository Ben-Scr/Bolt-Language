# Bolt desktop SDK

Extract the whole archive. On Windows run `setup.cmd`. On Linux, FreeBSD or macOS run `sh ./setup.sh`. Open a new terminal and run the following commands in a directory where you keep projects.

```sh
bolt version --json
bolt init Hello
bolt check Hello
bolt run Hello --release --require-native
```

The program prints `Hello from Bolt!`. To use the extracted SDK in place, invoke its `bin/bolt.exe` on Windows or `bin/bolt` on other systems. Include the output of `version --json` when reporting a compiler issue. See [SDK setup](SETUP.md) for installation paths, updates and removal.
