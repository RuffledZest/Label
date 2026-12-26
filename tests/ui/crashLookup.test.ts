// Reading an installed Label's crash notes with its linker maps (tools/package/crash-lookup.mjs).
// Run: node --test tests/ui
import { test } from "node:test";
import assert from "node:assert/strict";
// @ts-expect-error a plain script, without types
import { functionAt, lookUp, readable, readMap } from "../../tools/package/crash-lookup.mjs";

const map = readMap(` Label

 Timestamp is 6948a1f2 (Sun Dec 21 10:00:00 2025)

 Preferred load address is 0000000140000000

  Address         Publics by Value              Rva+Base               Lib:Object

 0000:00000000       __ImageBase                0000000140000000     <linker-defined>
 0001:00000000       ?play@Session@label@@QEAAXXZ 0000000140001000 f   Session.obj
 0001:00000200       main                       0000000140001200 f   Main.obj
 0002:00000000       ??_C@_00@                  0000000140009000     Main.obj

 Static symbols

 0001:00000100       helper                     0000000140001100 f   juce_core:juce_core.obj
`);

test("a map gives its build and its functions in order, without the data", () => {
  assert.equal(map.stamp, "6948a1f2");
  assert.deepEqual(map.functions.map((f: { name: string }) => f.name), ["?play@Session@label@@QEAAXXZ", "helper", "main"]);
});

test("a place belongs to the function that starts before it", () => {
  assert.equal(functionAt(map, 0x1000).name, "?play@Session@label@@QEAAXXZ");
  assert.equal(functionAt(map, 0x11ff).name, "helper");
  assert.equal(functionAt(map, 0xfff), null);
});

test("simple C++ names are readable, others stay", () => {
  assert.equal(readable("?play@Session@label@@QEAAXXZ"), "label::Session::play");
  assert.equal(readable("main"), "main");
  assert.equal(readable("??0Session@label@@QEAA@XZ"), "??0Session@label@@QEAA@XZ");
});

const note = (build: string) => `Label 0.9.0 (build ${build}) crashed.\r\n\r\nReason: access violation (0xc0000005), reading 0x8\r\n0: Label.exe + 0x1010\r\n1: Label.exe + 0x1200\r\n2: KERNEL32.DLL + 0x1234\r\n`;

test("each step in a program with a map gets its function; a return address counts for its caller", () => {
  const lines = lookUp(note("6948a1f2"), new Map([["label", map]])).split("\n");
  assert.match(lines[3], /label::Session::play \+ 0x10 {2}\[Session\.obj\]$/);
  assert.match(lines[4], /helper \+ 0xff/);
  assert.equal(lines[5], "2: KERNEL32.DLL + 0x1234");
});

test("maps of another build are called out", () => {
  assert.match(lookUp(note("11111111"), new Map([["label", map]])), /^These maps are of another build/);
});
