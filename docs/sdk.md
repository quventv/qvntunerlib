# C++ SDK

The headers in `include/qvntuner` are the whole public surface. They include the standard library and each other, nothing else; a test refuses a header that reaches further. Installing the library as a package comes with the build of 0.6.0; this page states what the headers promise.

## Requirements

| Item | Guarantee |
|---|---|
| Language | C++23 at the least: the headers use `std::expected`. |
| Compiler | GCC 16.2 on Windows x64 and on Linux. On macOS the payload is built with AppleClang, which the platform requires. Any other compiler is at the risk of the person who uses it. |
| Errors | A function that can fail returns `std::expected` and throws nothing. What a role of the library throws is logged with its cause and comes back as an `Error`, or as the empty value of a function that returns none. Only `std::bad_alloc` can leave a function. |
| Namespace | `qvntuner`. Everything in `qvn` is internal and absent from the installed headers. |

## Headers

| Header | Content |
|---|---|
| `qvntuner/qvntuner.hpp` | The session, its values, its errors and the version. |
| `qvntuner/session.hpp` | `Options`, `LogSink`, `Session`, `ChannelStream`. |
| `qvntuner/types.hpp` | `Channel`, `ScanStatus`, `SignalReading`, `Device`, `RecordingLease` and the enumerations they use. |
| `qvntuner/error.hpp` | `Error` and `code_of`. |
| `qvntuner/version.hpp` | `version()`. |
| `qvntuner/server.hpp` | `Server` and `ServerOptions`, in the `qvntuner::server` component. |
| `qvntuner/export.hpp` | `QVNTUNER_API`. |

## Moved-from objects

A `Session`, a `ChannelStream`, a `RecordingLease` or a `Server` that was moved from may only be destroyed or assigned to. Any other call on it fails a precondition and ends the program; the check is in every build.

## Threads

| Member | Rule |
|---|---|
| Every function of `Session` except the destructor and the move operations | May be called from any thread at the same time as any other. |
| Destructor and move operations of `Session` | Must not overlap another call on the same session. |
| `ChannelStream::read` | One thread at a time on one stream; separate streams are independent. |
| `LogSink::write` | Called from any thread of the library, so an implementation must be safe for concurrent use. At most five lines a minute reach it for one place of the code and one level. |
| `Server` | Started and destroyed from one thread; its frontends serve requests on threads of their own. |

## Lifetimes

| What | When its session is destroyed |
|---|---|
| A running scan | Stopped. |
| An open `ChannelStream` | Ended: `read` gives `StreamEnd::source_ended`. The stream may be read and destroyed after the session. |
| A `RecordingLease` | Void. Nothing releases it, as its tuner went with the session. |
| A `Server` over it | Keeps serving: the server holds the state of the session. The scan stops, the streams end and the device closes when the last of the two is gone. |

## Options

`Options::lock_wait` is more than zero and at most sixty seconds; any other value is `Error::invalid_option`. The entry point that opens a session from options, `Session::open`, comes with the build of the library and is not declared until it exists.

## Errors

`Error` lists every refusal and failure of the library. Values are only added, never renamed, removed or renumbered, so a `switch` without a default label keeps compiling until its compiler says a value is missing. `code_of` gives the stable code of a value, the one the HTTP interface writes in its refusals (`tuner.busy`, `scan.already_running`, `band_plan.unknown_plan`).
