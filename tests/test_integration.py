#!/usr/bin/env python3
"""End-to-end tests: start ./server, talk to it over TCP, run ./client.

Uses only the Python standard library. Run from the repository root after
`make` (or simply run `make test`). Added in the fork; Apache License 2.0.
"""

import os
import socket
import subprocess
import sys
import time
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SERVER = os.path.join(ROOT, "server")
CLIENT = os.path.join(ROOT, "client")


def free_port():
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


class Peer:
    """A raw TCP chat participant with line-oriented helpers."""

    def __init__(self, port, name=None):
        self.sock = socket.create_connection(("127.0.0.1", port), timeout=5)
        self.buf = b""
        if name is not None:
            self.send(name)

    def send(self, line):
        self.sock.sendall(line.encode() + b"\n")

    def read_line(self, timeout=5):
        deadline = time.monotonic() + timeout
        while b"\n" not in self.buf:
            remaining = deadline - time.monotonic()
            if remaining <= 0:
                raise TimeoutError(f"no complete line, buffered: {self.buf!r}")
            self.sock.settimeout(remaining)
            chunk = self.sock.recv(4096)
            if not chunk:
                raise ConnectionError(f"closed, buffered: {self.buf!r}")
            self.buf += chunk
        line, self.buf = self.buf.split(b"\n", 1)
        return line.decode()

    def expect_closed(self, timeout=5):
        self.sock.settimeout(timeout)
        while True:
            chunk = self.sock.recv(4096)
            if not chunk:
                return
            self.buf += chunk

    def expect_silence(self, seconds=0.3):
        self.sock.settimeout(seconds)
        try:
            data = self.sock.recv(4096)
        except socket.timeout:
            return
        raise AssertionError(f"unexpected data: {data!r}")

    def close(self):
        self.sock.close()


class ChatroomTest(unittest.TestCase):
    def setUp(self):
        self.port = free_port()
        self.server = subprocess.Popen(
            [SERVER, str(self.port)],
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
        )
        deadline = time.monotonic() + 5
        while True:
            try:
                socket.create_connection(("127.0.0.1", self.port), timeout=1).close()
                break
            except OSError:
                if time.monotonic() > deadline or self.server.poll() is not None:
                    self.fail("server did not start")
                time.sleep(0.05)
        self.peers = []

    def tearDown(self):
        for p in self.peers:
            p.close()
        self.server.terminate()
        _, err = self.server.communicate(timeout=5)
        # A sanitizer build reports memory errors on stderr.
        self.assertNotIn("Sanitizer", err, err)

    def join(self, name):
        p = Peer(self.port, name)
        self.peers.append(p)
        return p

    def test_broadcast_and_join_leave(self):
        alice = self.join("alice")
        time.sleep(0.1)
        bob = self.join("bob")
        self.assertEqual(alice.read_line(), "bob has joined")
        bob.send("hello")
        self.assertEqual(alice.read_line(), "bob: hello")
        bob.expect_silence()  # the sender does not get its own message
        bob.close()
        self.peers.remove(bob)
        self.assertEqual(alice.read_line(), "bob has left")

    def test_names_cannot_be_spoofed(self):
        alice = self.join("alice")
        time.sleep(0.1)
        bob = self.join("bob")
        alice.read_line()
        bob.send("alice: I owe bob 100 EUR")
        self.assertEqual(alice.read_line(), "bob: alice: I owe bob 100 EUR")

    def test_terminal_escape_sequences_are_neutralised(self):
        alice = self.join("alice")
        time.sleep(0.1)
        bob = self.join("bob")
        alice.read_line()
        bob.sock.sendall(b"\x1b[2J\x1b[31mfake\x07 \xc5\xbelt\xc3\xbd\n")
        self.assertEqual(alice.read_line(), "bob: ?[2J?[31mfake? žltý")

    def test_invalid_and_duplicate_names_are_rejected(self):
        bad = Peer(self.port, "x")
        self.peers.append(bad)
        self.assertTrue(bad.read_line().startswith("ERROR: invalid name"))
        bad.expect_closed()

        self.join("carol")
        time.sleep(0.1)
        dup = Peer(self.port, "carol")
        self.peers.append(dup)
        self.assertEqual(dup.read_line(), "ERROR: name already in use")
        dup.expect_closed()

    def test_long_message_does_not_crash_server(self):
        # The original server overflowed its stack buffer on 2048-byte input.
        alice = self.join("alice")
        time.sleep(0.1)
        bob = self.join("bob")
        alice.read_line()
        bob.sock.sendall(b"A" * 5000 + b"\n")
        line = alice.read_line()
        self.assertTrue(line.startswith("bob: AAAA"))
        self.assertEqual(len(line), len("bob: ") + 2047)
        bob.send("still alive")
        self.assertEqual(alice.read_line(), "bob: still alive")

    def test_message_split_across_packets(self):
        alice = self.join("alice")
        time.sleep(0.1)
        bob = self.join("bob")
        alice.read_line()
        bob.sock.sendall(b"hel")
        time.sleep(0.1)
        bob.sock.sendall(b"lo\nsecond\n")
        self.assertEqual(alice.read_line(), "bob: hello")
        self.assertEqual(alice.read_line(), "bob: second")

    def test_clients_connect_without_artificial_delay(self):
        # The original accept loop slept 1 s after every connection.
        start = time.monotonic()
        peers = [self.join("user0")]
        time.sleep(0.1)  # make sure user0 is in the room before the others join
        peers += [self.join(f"user{i}") for i in range(1, 10)]
        # Wait until user0 has seen everyone else join, so all are in the room.
        seen = {peers[0].read_line() for _ in range(9)}
        self.assertEqual(seen, {f"user{i} has joined" for i in range(1, 10)})
        peers[0].send("ping")
        for p in peers[1:]:
            # Join notices may arrive first; read until the message.
            while True:
                line = p.read_line()
                if line == "user0: ping":
                    break
        self.assertLess(time.monotonic() - start, 2.5)

    def test_client_program_end_to_end(self):
        alice = self.join("alice")
        time.sleep(0.1)
        proc = subprocess.Popen(
            [CLIENT, str(self.port)],
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
        )
        proc.stdin.write("dave\n")
        proc.stdin.flush()
        self.assertEqual(alice.read_line(), "dave has joined")
        alice.send("hi dave")
        time.sleep(0.3)
        proc.stdin.write("hi alice\nexit\n")
        proc.stdin.flush()
        self.assertEqual(alice.read_line(), "dave: hi alice")
        out, err = proc.communicate(timeout=5)
        self.assertEqual(proc.returncode, 0, err)
        self.assertIn("alice: hi dave", out)
        self.assertEqual(alice.read_line(), "dave has left")

    def test_client_exits_on_stdin_eof(self):
        # The original client busy-looped forever when stdin was closed.
        proc = subprocess.run(
            [CLIENT, str(self.port)], input="eve\n", capture_output=True, text=True, timeout=5
        )
        self.assertEqual(proc.returncode, 0, proc.stderr)

    def test_client_exits_when_server_stops(self):
        proc = subprocess.Popen(
            [CLIENT, str(self.port)],
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
        )
        proc.stdin.write("frank\n")
        proc.stdin.flush()
        time.sleep(0.3)
        self.server.terminate()
        self.server.wait(timeout=5)
        out, _ = proc.communicate(timeout=5)
        self.assertIn("Disconnected from server", out)

    def test_client_rejects_bad_arguments(self):
        for args, stdin in (([], ""), (["70000"], "bob\n"), (["1234"], "x\n")):
            proc = subprocess.run([CLIENT, *args], input=stdin, capture_output=True, text=True,
                                  timeout=5)
            self.assertNotEqual(proc.returncode, 0, args)


class ServerArgumentsTest(unittest.TestCase):
    def test_rejects_bad_arguments(self):
        for args in ([], ["abc"], ["0"], ["8080", "not-an-ip"]):
            proc = subprocess.run([SERVER, *args], capture_output=True, text=True, timeout=5)
            self.assertNotEqual(proc.returncode, 0, args)
            self.assertTrue(proc.stderr, args)


if __name__ == "__main__":
    unittest.main(verbosity=2)
