# Watch a Bolt project

From the extracted SDK directory, pass your project path to the watcher. It requires Python 3.11 or newer and the SDK's compiler-host library.

```sh
python3 bin/bolt-watch.py /path/to/project --once
python3 bin/bolt-watch.py /path/to/project
```

The first command compiles and runs the project once. The second keeps the compiler alive and reloads after source changes. Press Ctrl+C to stop. Use `--library PATH` to select a compiler-host library explicitly, or `--help` to see the watch and automation options.
