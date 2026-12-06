// This module runs unchanged in a browser and Node.
export async function verify(initialize) {
  const firstLog = [], secondLog = [], errors = [];
  function check(ok, message) { if (!ok) throw new Error(message); }
  function checkDrops(lines, label) {
    const expected = ["direct", "owner", "shared"].map(kind => "drop " + label + "/" + kind);
    check(JSON.stringify(lines.map(String).sort()) === JSON.stringify(expected), JSON.stringify(lines));
  }
  function make(log) { return initialize({print: s => log.push(s), printErr: s => errors.push(s)}); }
  const first = await make(firstLog), second = await make(secondLog);
  const unusedLog = [];
  const unused = await make(unusedLog);
  unused.shutdown();
  check(!unusedLog.length, "An unused module ran a destructor");
  function run(app, arg, expected) {
    const actual = app.callMain([arg]);
    check(actual === expected, "callMain(" + arg + ") returned " + actual + ", expected " + expected);
  }
  const partial = await make(unusedLog);
  run(partial, "unused", 1);
  partial.shutdown();
  check(!unusedLog.length, "Partial initialization ran an uninitialized destructor");
  run(first, "Funke 🌍", 1);
  run(first, "Funke 🌍", 41);
  run(second, "other", 1);
  run(second, "other", 41);
  run(first, "throw", 1);
  run(first, "Funke 🌍", 42);
  run(second, "other", 42);
  check(errors.some(s => s.includes("retry static initialization")), "Missing constructor diagnostic");
  check(errors.some(s => s.includes("entry failure")), "Missing entry diagnostic");
  check(!firstLog.length && !secondLog.length, "A static was destroyed during callMain");
  first.shutdown();
  first.shutdown();
  checkDrops(firstLog, "Funke 🌍");
  check(!secondLog.length, "Shutting down one factory affected another");
  let stopped = false;
  try { first.callMain([]); } catch (e) { stopped = e.message.includes("shut down"); }
  check(stopped, "callMain accepted a shut down instance");
  run(second, "other", 43);
  second.shutdown();
  checkDrops(secondLog, "other");

  const deferredLog = [];
  const deferred = await initialize({printErr: () => {}, print(line) {
    if (line === "closing") {
      deferred.shutdown();
      check(!deferredLog.length, "Shutdown ran inside an active entry");
    } else {
      deferredLog.push(line);
      deferred.shutdown(); // A destructor can itself invoke a host callback.
    }
  }});
  run(deferred, "callback", 1);
  run(deferred, "callback", 41);
  run(deferred, "close", 0);
  checkDrops(deferredLog, "callback");
}
