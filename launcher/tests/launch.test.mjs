import assert from "node:assert/strict";
import { test } from "node:test";
import { STAGES, addRecent, begin, ended, lineReader, next, parseAddress, readRecent } from "../resources/launch.mjs";

test("an address gets the standard port and lower case", () => {
  assert.equal(parseAddress(" Play.Example.com "), "play.example.com:30120");
  assert.equal(parseAddress("192.168.1.20:4000"), "192.168.1.20:4000");
  assert.equal(parseAddress("localhost"), "localhost:30120");
});

test("text that is not an address is refused, also when it looks like a command", () => {
  for (const bad of ["", "a b", "a&calc", 'a"', "a;b", "--stop", "-a", "a.-b", "a..b", "a:0", "a:65536", "a:1:2", "http://a", "1.2.3", "256.1.1.1", "a\nb", "a%PATH%", "x".repeat(300)]) {
    assert.equal(parseAddress(bad), null, bad);
  }
});

test("the reader joins pieces and ignores other text", () => {
  const lines = [];
  const read = lineReader((line) => lines.push(line));
  read('{"stage":"ga');
  read('me"}\r\nhello\nnull\n{"result":0,"text":""}\n{"st');
  assert.deepEqual(lines, [{ stage: "game" }, { result: 0, text: "" }]);
});

test("the stages go only forward, and a result ends the attempt", () => {
  let now = begin("a:1");
  for (const [name] of STAGES) now = next(now, { stage: name });
  assert.equal(now.step, 5);
  assert.equal(next(now, { stage: "game" }).step, 5);
  assert.equal(next(begin("a:1"), { stage: "other" }).step, 0);
  assert.equal(next(now, { result: 0 }).state, "done");
  const failed = next(begin("a:1"), { result: 3, text: "Other mods." });
  assert.deepEqual([failed.state, failed.reason], ["failed", "Other mods."]);
  assert.equal(next(failed, { stage: "world" }), failed);
});

test("a program that ends without a result is a failure", () => {
  assert.equal(ended(begin("a:1")).state, "failed");
  const done = next(begin("a:1"), { result: 0 });
  assert.equal(ended(done), done);
});

test("the list of recent servers has five different valid addresses", () => {
  assert.deepEqual(addRecent(["a:1", "b:1"], "b:1"), ["b:1", "a:1"]);
  assert.equal(addRecent(["a:1", "b:1", "c:1", "d:1", "e:1"], "f:1").length, 5);
  assert.deepEqual(readRecent('["a:1", "x & y", 5]'), ["a:1"]);
  assert.deepEqual(readRecent("broken"), []);
  assert.deepEqual(readRecent('{"a":1}'), []);
});
