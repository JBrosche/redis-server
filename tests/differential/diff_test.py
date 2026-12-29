#!/usr/bin/env python3
"""Differential testing, send the same random commands to real Redis and to our
server, and stop at the first reply that differs.

    python tests/differential/diff_test.py                  # 1,000,000 commands
    python tests/differential/diff_test.py --count 5000000
    python tests/differential/diff_test.py --seed 42        # repeat an earlier run

Everything is compared to the real Redis

Exits with 0 if every reply matched, 1 on a mismatch, 2 if a server is unreachable
or drops the connection.

Not covered: the NX/XX/GT/LT options of EXPIRE, which our server does not support,
and malformed protocol input, which the RespParser unit tests cover.
"""
import argparse
import random
import sys
import time
from collections import Counter, deque

import redis

PREFIX = "difftest:"

# few keys, so that commands keep hitting keys that already hold something
STRING_KEYS = [f"{PREFIX}str{i}" for i in range(4)]
LIST_KEYS = [f"{PREFIX}list{i}" for i in range(4)]
HASH_KEYS = [f"{PREFIX}hash{i}" for i in range(4)]
ALL_KEYS = STRING_KEYS + LIST_KEYS + HASH_KEYS

FIELDS = ["", "f1", "f2", "f3", "f4", "field with spaces"]

VALUES = [
    "", "a", "hello world", "line\r\nbreak", b"\x00\xff binary", "z" * 300,
    # numbers, and things that only look like numbers, for INCR and DECR.
    "0", "7", "-3", "007", "+1", " 1", "1.5",
    "9223372036854775806", "9223372036854775807",    # INT64_MAX
    "-9223372036854775808", "9223372036854775808",   # INT64_MIN, INT64_MAX + 1
]

# used for commands that expect an index or a count
INTEGERS = ["0", "1", "2", "3", "5", "100", "-1", "-2", "-3", "-100",
            "9223372036854775807", "-9223372036854775808",
            "9223372036854775808", "abc", "", "01", "+1", "1.5"]

# timeouts are either days away or already over, so no key can expire on one
# server a moment before the other in the middle of the random stream
# check_expiry() covers keys that really do expire.
BAD_TIMEOUTS = ["0", "-1", "abc", "", "1.5", "9223372036854775807",
                "9223372036854775", "9223372036854776"]
TIMEOUTS = {
    "EX": ["1000000", "2000000"],                # seconds from now
    "PX": ["1000000000", "2000000000"],          # milliseconds from now
    "EXAT": ["4102444800", "1"],                 # the years 2100 and 1970
    "PXAT": ["4102444800000", "1"],
}


# ---------- Generating commands ----------

class CommandGenerator:
    """makes random commands"""

    def __init__(self, seed):
        self.rng = random.Random(seed)

    def next(self):
        roll = self.rng.random()
        if roll < 0.01:
            return self.unknown_command()
        command = self.rng.choice(self.MAKERS)(self)
        if roll < 0.04:
            command = self.break_arity(command)
        if self.rng.random() < 0.1:
            command[0] = command[0].lower()   # names are case insensitive
        return command

    def key(self, usual_keys):
        """usually a key of the right type but sometimes any key (for WRONGTYPE)"""
        return self.rng.choice(usual_keys if self.rng.random() < 0.8 else ALL_KEYS)

    def some(self, choices, most=4):
        return self.rng.choices(choices, k=self.rng.randint(1, most))

    # strings
    def ping(self):
        return ["PING"] + self.rng.choice([[], [self.rng.choice(VALUES)]])

    def echo(self):
        return ["ECHO", self.rng.choice(VALUES)]

    def get(self):
        return ["GET", self.key(STRING_KEYS)]

    def set(self):
        return ["SET", self.key(STRING_KEYS), self.rng.choice(VALUES)]

    def set_with_options(self):
        command = self.set()
        for _ in range(self.rng.randint(1, 3)):
            option = self.rng.choice(["NX", "XX", "GET", "KEEPTTL", "BOGUS",
                                      "EX", "PX", "EXAT", "PXAT"])
            command.append(option)
            # now and then leave the timeout out which is a syntax error
            if option in TIMEOUTS and self.rng.random() < 0.95:
                good = self.rng.random() < 0.7
                command.append(self.rng.choice(TIMEOUTS[option] if good else BAD_TIMEOUTS))
        return command

    def incr_or_decr(self):
        return [self.rng.choice(["INCR", "DECR"]), self.key(STRING_KEYS)]

    def mget(self):
        return ["MGET"] + self.some(ALL_KEYS)

    def mset(self):
        command = ["MSET"]
        for key in self.some(STRING_KEYS, most=3):
            command += [key, self.rng.choice(VALUES)]
        return command

    # any type
    def del_or_exists(self):
        return [self.rng.choice(["DEL", "EXISTS"])] + self.some(ALL_KEYS, most=3)

    def expire(self):
        timeouts = TIMEOUTS["EX"] * 4 + BAD_TIMEOUTS
        return ["EXPIRE", self.rng.choice(ALL_KEYS), self.rng.choice(timeouts)]

    def ttl(self):
        return ["TTL", self.rng.choice(ALL_KEYS)]

    # lists / deques
    def push(self):
        name = self.rng.choice(["LPUSH", "RPUSH"])
        return [name, self.key(LIST_KEYS)] + self.some(VALUES)

    def pop(self):
        command = [self.rng.choice(["LPOP", "RPOP"]), self.key(LIST_KEYS)]
        if self.rng.random() < 0.4:
            command.append(self.rng.choice(INTEGERS))
        return command

    def llen(self):
        return ["LLEN", self.key(LIST_KEYS)]

    def lrange(self):
        return ["LRANGE", self.key(LIST_KEYS),
                self.rng.choice(INTEGERS), self.rng.choice(INTEGERS)]

    # hashes
    def hset(self):
        command = ["HSET", self.key(HASH_KEYS)]
        for field in self.some(FIELDS):
            command += [field, self.rng.choice(VALUES)]
        return command

    def hget(self):
        return ["HGET", self.key(HASH_KEYS), self.rng.choice(FIELDS)]

    def hdel(self):
        return ["HDEL", self.key(HASH_KEYS)] + self.some(FIELDS)

    def hgetall(self):
        return ["HGETALL", self.key(HASH_KEYS)]

    # list of methods
    MAKERS = [ping, echo, get, set, set_with_options, incr_or_decr, mget, mset,
              del_or_exists, expire, ttl, push, pop, llen, lrange,
              hset, hget, hdel, hgetall]

    # mistakes
    def unknown_command(self):
        name = self.rng.choice(["FOO", "getx", "N" * 200])
        return [name] + self.rng.choices(VALUES, k=self.rng.randint(0, 5))

    def break_arity(self, command):
        """Drop the last argument or add one too many."""
        # 4th argument to EXPIRE is an option I didn't support
        if command[0] == "EXPIRE" or self.rng.random() < 0.5:
            return command[:-1] if len(command) > 1 else command
        return command + ["extra"]


# ---------- Talking to server ----------

class ServerError(Exception):
    """The server can't be reached, hung up, or stopped answering."""


class Server:
    """One connection using Redis"""

    def __init__(self, name, port):
        self.name = name
        self.port = port
        self.connection = redis.Connection(port=port, protocol=2, socket_timeout=10)

    def send(self, commands):
        try:
            self.connection.send_packed_command(self.connection.pack_commands(commands))
        except (redis.ConnectionError, redis.TimeoutError) as error:
            raise ServerError(f"{self.name} (port {self.port}): {error}") from error

    def read_reply(self):
        try:
            return self.connection.read_response()
        except redis.ResponseError as error:
            # an error reply is a reply too. redis-py cuts "ERR " off the text,
            # so the code is compared separately.
            return ("error", error.status_code, str(error))
        except (redis.ConnectionError, redis.TimeoutError) as error:
            raise ServerError(f"{self.name} (port {self.port}): {error}") from error

    def ask(self, *command):
        self.send([command])
        return self.read_reply()


# ---------- Comparing replies ----------

def same_reply(command, real, ours):
    if real == ours:
        return type(real) is type(ours)
    name = command[0].upper()
    if name == "HGETALL" and isinstance(real, list) and isinstance(ours, list):
        # Redis doesn't promise any field order, so compare sorted pairs.
        return len(real) == len(ours) and pairs(real) == pairs(ours)
    if name == "TTL" and isinstance(real, int) and isinstance(ours, int):
        # servers run a command at slightly different moments so a TTL can
        # round differently. -1 and -2 have meanings and must match exactly.
        return real >= 0 and ours >= 0 and abs(real - ours) <= 1
    return False


def pairs(flat):
    return sorted(zip(flat[::2], flat[1::2]))


class Mismatch(Exception):
    def __init__(self, command, real, ours):
        super().__init__("replies differ")
        self.command, self.real, self.ours = command, real, ours


def run_batch(real, ours, commands, history):
    """Send all the commands at once then compare reply by reply"""
    real.send(commands)
    ours.send(commands)
    for command in commands:
        real_reply, our_reply = real.read_reply(), ours.read_reply()
        if not same_reply(command, real_reply, our_reply):
            raise Mismatch(command, real_reply, our_reply)
        history.append(command)


def check_expiry(real, ours, history):
    """Let keys of every type expire and check they're gone"""
    text, number, items, fields, kept = (
        f"{PREFIX}expiry:{name}" for name in ("text", "number", "items", "fields", "kept"))
    run_batch(real, ours, [
        ["DEL", text, number, items, fields, kept],
        ["SET", text, "v", "PX", "50"],
        ["SET", number, "41", "PX", "50"],
        ["RPUSH", items, "a", "b"], ["EXPIRE", items, "1"],
        ["HSET", fields, "f", "v"], ["EXPIRE", fields, "1"],
        # plain SET removes the timeout so this key has to survive
        ["SET", kept, "v", "PX", "50"], ["SET", kept, "v2"],
    ], history)
    time.sleep(1.2)   # longer than every timeout above
    run_batch(real, ours, [
        ["GET", text], ["TTL", text], ["DEL", text],
        ["INCR", number], ["TTL", number],            # starts again from 0
        ["LLEN", items], ["RPUSH", items, "c"], ["LRANGE", items, "0", "-1"],
        ["HGETALL", fields], ["EXISTS", fields],
        ["GET", kept], ["TTL", kept],
        ["DEL", number, items, kept],
    ], history)


# ---------- Reporting ----------

def report(mismatch, history, seed):
    print("\nMISMATCH")
    print("  command:   ", show(mismatch.command))
    print("  real Redis:", mismatch.real)
    print("  our server:", mismatch.ours)
    keys = {arg for arg in mismatch.command[1:]
            if isinstance(arg, str) and arg.startswith(PREFIX)}
    if keys:
        print("\nLast commands before it that used the same keys:")
        for command in [c for c in history if keys.intersection(c[1:])][-10:]:
            print("  ", show(command))
    print(f"\nRepeat this run with: --seed {seed}")


def show(command):
    return " ".join([command[0]] + [repr(arg) for arg in command[1:]])


# ---------- Main ----------

def main():
    parser = argparse.ArgumentParser(description="Compare our server with real Redis.")
    parser.add_argument("--count", type=int, default=1_000_000, help="how many random commands")
    parser.add_argument("--seed", type=int, help="repeat the run that had this seed")
    parser.add_argument("--batch", type=int, default=100, help="commands sent at once")
    parser.add_argument("--real-port", type=int, default=6379)
    parser.add_argument("--our-port", type=int, default=6380)
    args = parser.parse_args()
    if args.count < 1 or args.batch < 1:
        parser.error("--count and --batch must be at least 1")

    seed = args.seed if args.seed is not None else random.randrange(1_000_000)
    generator = CommandGenerator(seed)
    real = Server("real Redis", args.real_port)
    ours = Server("our server", args.our_port)
    history = deque(maxlen=5000)
    counts = Counter()
    done = 0
    started = time.monotonic()

    try:
        info = real.ask("INFO", "server")
        if not isinstance(info, bytes):
            sys.exit(f"Port {args.real_port} doesn't look like real Redis: INFO gave {info}")
        version = info.split(b"redis_version:")[1].split()[0].decode()
        print(f"Real Redis {version} on port {args.real_port}, "
              f"our server on port {args.our_port}, seed {seed}")

        # server has no FLUSHALL so start clean by deleting the test keys
        real.ask("DEL", *ALL_KEYS)
        ours.ask("DEL", *ALL_KEYS)

        check_expiry(real, ours, history)
        next_progress = 100_000
        while done < args.count:
            size = min(args.batch, args.count - done)
            commands = [generator.next() for _ in range(size)]
            run_batch(real, ours, commands, history)
            counts.update(command[0].upper() for command in commands)
            done += size
            if done >= next_progress:
                print(f"  {done:,} commands match")
                next_progress += 100_000
        check_expiry(real, ours, history)

        real.ask("DEL", *ALL_KEYS)
        ours.ask("DEL", *ALL_KEYS)
    except Mismatch as mismatch:
        report(mismatch, history, seed)
        return 1
    except ServerError as error:
        print(f"\n{error}\nAfter {done:,} matching commands, seed {seed}. "
              "Are both servers running?", file=sys.stderr)
        return 2

    seconds = time.monotonic() - started
    print(f"All {done:,} replies match ({seconds:.0f} s).")
    print("  " + ", ".join(f"{name[:10]} {n:,}" for name, n in sorted(counts.items())))
    return 0


if __name__ == "__main__":
    sys.exit(main())