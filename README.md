# Fluxer Connector Squirrel

Fluxer Connector is a **VCMP 0.4 Plugin** that exposes the Fluxer REST API and Gateway to Squirrel. The C++ layer is responsible only for networking: HTTPS, WebSocket frames, heartbeats, reconnect/resume, rate-limit retries and thread-safe queues.

## Quick start

```squirrel
const FLUXER_TOKEN      = "YOUR_BOT_TOKEN";
const FLUXER_CHANNEL_ID = "YOUR_CHANNEL_ID";

function onScriptLoad() {
    // Optional for a single non-sharded bot. Call it before Connect.
    Fluxer.ConfigureGateway(0, 1);

    if (!Fluxer.Connect(FLUXER_TOKEN)) throw "The Fluxer workers could not be started";
}

function onFluxerReady(bot) {
    print(format("Fluxer authenticated as %s (%s)", bot.Username, bot.UserID));
    Fluxer.SendMessage(FLUXER_CHANNEL_ID, "VC:MP server is online.");
}

function onPlayerChat(player, message) {
    Fluxer.SendMessage(FLUXER_CHANNEL_ID, format("**%s:** %s", player.Name, message));
    return 1;
}

function onFluxerMessage(message) {
    if (message.ChannelID != FLUXER_CHANNEL_ID || message.AuthorBot) return;

    Message(format(
        "[#7C3AED][Fluxer][#FFFFFF] %s: %s",
        message.AuthorName,
        message.Content
    ));
}

function onFluxerResponse(response) {
    if (response.StatusCode < 200 || response.StatusCode >= 300) {
        print(format(
            "Fluxer request %d failed: HTTP %d: %s",
            response.RequestID,
            response.StatusCode,
            response.Body
        ));
    }
}

function onFluxerError(message) {
    print("Fluxer error: " + message);
}

function onScriptUnload() {
    Fluxer.Disconnect();
}
```

## Function return conventions

REST functions return a positive numeric request ID when the request was accepted into the local queue. They return `false` when it could not be queued. Acceptance is not an HTTP success: the final status and body arrive asynchronously in `onFluxerResponse`.

Gateway command functions return `true` when the command was queued and `false` when it was rejected locally. Connection state functions return a boolean.

## Connection functions

### `Fluxer.Connect(token[, apiUrl])`

Starts the REST worker and connects the Gateway worker.

- `token`: Fluxer bot token string, without adding the `Bot ` prefix.
- `apiUrl`: optional REST base URL. Default: `https://api.fluxer.app/v1`.
- Returns `true` if the local workers were started, otherwise `false`.

`true` does not mean the bot has authenticated. Wait for `onFluxerReady` or check `Fluxer.IsReady()`.

```squirrel
if (!Fluxer.Connect("YOUR_BOT_TOKEN")) print("Could not start Fluxer");
```

### `Fluxer.Disconnect()`

Stops the REST and Gateway workers, clears the queued work and removes the bot token and session state from native memory. Returns `true`.

```squirrel
Fluxer.Disconnect();
```

### `Fluxer.IsRunning()`

Returns `true` while the native workers are active. It does not prove that Gateway authentication has completed.

### `Fluxer.IsReady()`

Returns `true` after the current Gateway session has received `READY`. It becomes false after disconnecting.

## Message functions

### `Fluxer.SendMessage(channelId, content)`

Sends a simple text message through `POST /channels/{channelId}/messages`.

- `channelId`: destination channel ID as a string.
- `content`: plain message content.
- Returns a request ID or `false`.

```squirrel
local requestId = Fluxer.SendMessage("CHANNEL_ID", "Hello from VC:MP!");
if (requestId == false)
    print("The message was not queued");
```

### `Fluxer.SendPayload(channelId, payloadJson)`

Sends a complete message payload. Use this for embeds, replies, allowed mentions, components and any other JSON field supported by Fluxer.

```squirrel
local payload = "{\"content\":\"Server status\",\"embeds\":[{\"title\":\"VC:MP\",\"description\":\"The server is online\",\"color\":8134381}]}";

local requestId = Fluxer.SendPayload("CHANNEL_ID", payload);
```

`payloadJson` must be valid JSON. Squirrel tables are not serialized automatically.

### `Fluxer.EditMessage(channelId, messageId, payloadJson)`

Edits a message using `PATCH /channels/{channelId}/messages/{messageId}`. Returns a request ID or `false`.

```squirrel
Fluxer.EditMessage(
    "CHANNEL_ID",
    "MESSAGE_ID",
    "{\"content\":\"Updated server status\"}"
);
```

### `Fluxer.DeleteMessage(channelId, messageId)`

Deletes a message using `DELETE /channels/{channelId}/messages/{messageId}`. Returns a request ID or `false`.

```squirrel
Fluxer.DeleteMessage("CHANNEL_ID", "MESSAGE_ID");
```

### `Fluxer.Multipart(method, path, payloadJson, filePath[, fileName])`

Queues a multipart REST request containing `payload_json` and one file part named `files[0]`.

- `method`: HTTP method such as `POST` or `PATCH`.
- `path`: route relative to the configured API URL; it must begin with `/`.
- `payloadJson`: valid JSON payload, including attachment metadata required by the route.
- `filePath`: path readable by the VC:MP server process.
- `fileName`: optional name reported to Fluxer. If omitted, libcurl uses the source filename.
- Returns a request ID or `false`.

```squirrel
local payload = "{\"content\":\"Latest server screenshot\",\"attachments\":[{\"id\":\"0\",\"filename\":\"server.png\"}]}";

Fluxer.Multipart(
    "POST",
    "/channels/CHANNEL_ID/messages",
    payload,
    "screenshots/server.png",
    "server.png"
);
```

One file is supported per `Multipart` call in version 1.0.0.

## Generic REST functions

### `Fluxer.Request(method, path[, jsonBody])`

Queues an authenticated request to any bot-accessible Fluxer REST route.

- `method`: `GET`, `POST`, `PUT`, `PATCH` or `DELETE`.
- `path`: API-relative path beginning with `/`. Query parameters may be included.
- `jsonBody`: optional valid JSON string.
- Returns a request ID or `false`.

```squirrel
local meRequest = Fluxer.Request("GET", "/users/@me");

local messagesRequest = Fluxer.Request(
    "GET",
    "/channels/CHANNEL_ID/messages?limit=25"
);

local createRequest = Fluxer.Request(
    "POST",
    "/channels/CHANNEL_ID/messages",
    "{\"content\":\"Created with Request\"}"
);
```

Requests are serialized by the REST worker. HTTP `429` responses are retried up to three times using the returned `retry_after` value.

### HTTP aliases

These methods have the same behavior and return value as `Fluxer.Request`:

```squirrel
Fluxer.Get(path[, jsonBody])
Fluxer.Post(path[, jsonBody])
Fluxer.Put(path[, jsonBody])
Fluxer.Patch(path[, jsonBody])
Fluxer.Delete(path[, jsonBody])
```

Examples:

```squirrel
Fluxer.Get("/users/@me");
Fluxer.Post("/channels/CHANNEL_ID/messages", "{\"content\":\"Hello\"}");
Fluxer.Patch("/channels/CHANNEL_ID/messages/MESSAGE_ID", "{\"content\":\"Edited\"}");
Fluxer.Delete("/channels/CHANNEL_ID/messages/MESSAGE_ID");
```

## Gateway functions

### `Fluxer.ConfigureGateway(shardIndex, shardCount[, identifyFlags])`

Configures fields sent in the Gateway Identify payload. Call it before `Fluxer.Connect`.

- `shardIndex`: zero-based index of this shard.
- `shardCount`: total number of shards; must be at least 1.
- `identifyFlags`: optional integer bit field accepted by Fluxer. Default: `0`.
- Returns `true` when accepted or `false` for invalid values or an already-running connector.

Single-process bots normally use:

```squirrel
Fluxer.ConfigureGateway(0, 1);
```

### `Fluxer.SetPresence(dataJson)`

Queues Gateway opcode `3`. The argument is the JSON value used as the opcode's `d` field.

```squirrel
Fluxer.SetPresence("{\"since\":null,\"activities\":[{\"name\":\"VC:MP\",\"type\":0}],\"status\":\"online\",\"afk\":false}");
```

### `Fluxer.UpdateVoiceState(dataJson)`

Queues Gateway opcode `4` with the provided JSON as `d`. This performs Gateway voice-state signalling; it does not implement LiveKit media transport or send audio.

```squirrel
Fluxer.UpdateVoiceState("{\"guild_id\":\"GUILD_ID\",\"channel_id\":\"VOICE_CHANNEL_ID\",\"self_mute\":false,\"self_deaf\":true}");
```

### `Fluxer.RequestGuildMembers(dataJson)`

Queues Gateway opcode `8`, normally used to request members for a guild.

```squirrel
Fluxer.RequestGuildMembers("{\"guild_id\":\"GUILD_ID\",\"query\":\"\",\"limit\":0}");
```

### `Fluxer.GatewaySend(opcode, dataJson)`

Queues an arbitrary Gateway command.

- `opcode`: integer Gateway opcode.
- `dataJson`: valid JSON used as the command's `d` field.
- Returns `true` if queued, otherwise `false`.

```squirrel
Fluxer.GatewaySend(3, "{\"status\":\"idle\",\"activities\":[],\"afk\":false}");
```

Prefer the named helpers when one exists because they make the script's intent clearer.

## Squirrel callbacks

Callbacks are optional and always execute on the VC:MP main thread during `OnServerFrame`. Worker threads never call Squirrel directly.

### `onFluxerReady(bot)`

Called after Gateway authentication. `bot` contains:

- `UserID`: authenticated bot user ID.
- `Username`: authenticated bot username.
- `Raw`: raw JSON from the READY dispatch.

```squirrel
function onFluxerReady(bot)
{
    print(format("Ready: %s (%s)", bot.Username, bot.UserID));
}
```

### `onFluxerMessage(message)`

Convenient callback for `MESSAGE_CREATE`. `message` contains:

- `ID`, `ChannelID` and `GuildID`.
- `AuthorID`, `AuthorName` and `AuthorBot`.
- `Content`.
- `Raw`, containing the complete message JSON.

```squirrel
function onFluxerMessage(message)
{
    if (message.AuthorBot)
        return;

    print(format("%s: %s", message.AuthorName, message.Content));
}
```

### `onFluxerEvent(eventName, jsonData)`

Called for every Gateway dispatch. `eventName` is the original uppercase event name and `jsonData` is the raw JSON from its `d` field.

```squirrel
function onFluxerEvent(eventName, jsonData)
{
    print("Gateway dispatch: " + eventName);
}
```

### `onFluxerDispatch(event)`

Structured callback for every Gateway dispatch. `event` contains:

- `Name`: original Gateway event name.
- `Sequence`: Gateway sequence number.
- `Raw`: raw JSON from the `d` field.
- `Data`: the same JSON recursively converted into Squirrel tables, arrays, strings, integers, floats, booleans and nulls.

```squirrel
function onFluxerDispatch(event)
{
    print(format("Dispatch %s, sequence %d", event.Name, event.Sequence));

    if (event.Name == "MESSAGE_DELETE")
        print("Deleted message: " + event.Data.id);
}
```

### Event-specific callbacks

Each dispatch name is converted automatically to a Squirrel callback name. The callback receives the parsed `Data` value:

```text
MESSAGE_CREATE       -> onFluxerMessageCreate(data)
MESSAGE_UPDATE       -> onFluxerMessageUpdate(data)
MESSAGE_DELETE       -> onFluxerMessageDelete(data)
MESSAGE_REACTION_ADD -> onFluxerMessageReactionAdd(data)
GUILD_MEMBER_ADD     -> onFluxerGuildMemberAdd(data)
GUILD_MEMBER_REMOVE  -> onFluxerGuildMemberRemove(data)
CHANNEL_CREATE       -> onFluxerChannelCreate(data)
CHANNEL_UPDATE       -> onFluxerChannelUpdate(data)
TYPING_START         -> onFluxerTypingStart(data)
VOICE_STATE_UPDATE   -> onFluxerVoiceStateUpdate(data)
```

`READY` is delivered through `onFluxerReady`. `MESSAGE_CREATE` triggers both the detailed `onFluxerMessageCreate(data)` callback and the simplified `onFluxerMessage(message)` callback.

```squirrel
function onFluxerGuildMemberAdd(data)
{
    print("A member joined guild " + data.guild_id);
}

function onFluxerMessageReactionAdd(data)
{
    print("Reaction added to message " + data.message_id);
}
```

### `onFluxerResponse(response)`

Called when a queued REST request finishes. `response` contains:

- `RequestID`: ID returned by the original Squirrel function.
- `StatusCode`: HTTP response status.
- `Route`: requested API path.
- `Body`: response body as an unmodified string.
- `Data`: parsed JSON, or `null` when the response is empty or not valid JSON.

Use `RequestID` to associate asynchronous responses with script state:

```squirrel
local pendingStatusRequest = Fluxer.Get("/users/@me");

function onFluxerResponse(response)
{
    if (response.RequestID != pendingStatusRequest)
        return;

    if (response.StatusCode >= 200 && response.StatusCode < 300)
        print("Authenticated user: " + response.Data.username);
    else
        print(format("HTTP %d: %s", response.StatusCode, response.Body));
}
```

### `onFluxerError(message)`

Called for local validation, transport, WebSocket or worker errors. The argument is a human-readable string.

### `onFluxerDisconnect(reason)`

Called when a Gateway connection ends. The current implementation supplies an empty reason string. Temporary network failures may be followed by an automatic reconnect and session resume.

## Build architecture

The vendored curl 8.21.0 source is compiled automatically before the plugin for the selected configuration and architecture. You do not install or download libcurl separately.

```text
Squirrel call
    -> bounded native queue
        -> static libcurl REST/Gateway transport
            -> main-thread Squirrel callback
```

### Architecture names

- `x86`: 32-bit output (`rel32` or `dbg32`). This is also commonly called x32 or i386.
- `x64`: 64-bit output (`rel64` or `dbg64`). This is also commonly called amd64 or x86_64.

## Building on Windows

Required software:

- Visual Studio 2026 with the Desktop development with C++ workload.
- CMake 3.20 or newer available in `PATH`.
- The included `premake/premake5.exe`.

Generate the Visual Studio 2026 solution:

```bat
premake\premake5.exe vs2026
```

or:

```bat
premake\win-build.bat
```

`fluxer_connector.slnx` is generated in the repository root. Visual Studio 2026 uses this newer solution format. Open it and select one of:

```text
Debug   | Win32 (x86)
Release | Win32 (x86)
Debug   | x64
Release | x64
```

You can also build from a Developer Command Prompt:

```bat
msbuild fluxer_connector.slnx /m /p:Configuration=Release /p:Platform=Win32
msbuild fluxer_connector.slnx /m /p:Configuration=Release /p:Platform=x64
```

The pre-build step compiles the vendored curl statically with Schannel. No vcpkg, curl SDK, libcurl DLL, OpenSSL DLL, zlib DLL or manual curl download is required.

Windows outputs:

```text
bin/windows/x86/Debug/fluxer04dbg32.dll
bin/windows/x64/Debug/fluxer04dbg64.dll
bin/windows/x86/Release/fluxer04rel32.dll
bin/windows/x64/Release/fluxer04rel64.dll
```

## Building on Linux

To compile the project, ensure that the necessary packages (compiler, CMake, OpenSSL, and multilib) are installed via your distribution's package manager.

The curl source is already provided under vendor/curl, so there is no need to install external curl development packages or download a separate archive. The generated Makefile invokes premake/build-curl.sh, which configures and compiles that source automatically.

### 1. Install the build tools and TLS development files

For both 64-bit and 32-bit builds:

```sh
sudo dpkg --add-architecture i386
sudo apt update
sudo apt install -y \
    build-essential \
    gcc-multilib \
    g++-multilib \
    cmake \
    ca-certificates \
    libssl-dev \
    libssl-dev:i386
```

Why these packages are needed:

- `build-essential`: GNU Make, GCC and the native C/C++ runtime headers.
- `gcc-multilib` and `g++-multilib`: allow `-m32` compilation on a 64-bit Ubuntu installation.
- `cmake`: builds the vendored curl source.
- `libssl-dev` and `libssl-dev:i386`: OpenSSL headers and libraries used as curl's Linux TLS backend for x64 and x86 respectively.
- `ca-certificates`: provides the trusted certificate store used to verify Fluxer's HTTPS and WSS certificates.

### 2. Install Premake 5.0.0

The Linux build target is Premake **5.0.0**. Verify the installed version before generating the Makefiles:

```sh
premake5 --version
```

The command must report `5.0.0`. Download the Linux archive from the official Premake releases page and install its `premake5` executable in `/usr/local/bin`:

```sh
tar -xzf premake-5.0.0-linux.tar.gz
sudo install -m 0755 premake5 /usr/local/bin/premake5
premake5 --version
```

Premake 5.0.0 final has not yet been published by the Premake project. Until the official `v5.0.0` release and its Linux archive exist, this exact installation step cannot be completed from an official download. Do not silently substitute a beta build when producing the project's official Ubuntu 22.04 artifacts.

This installs Premake, not libcurl. Libcurl is already part of the repository.

### 3. Generate GNU Makefiles

From the repository root:

```sh
premake5 gmake
```

The generated Makefile stays under `build/projects/`; output libraries remain under `bin/`.

### 4. Build 64-bit Linux

```sh
make -C build/projects config=release_x64
```

Debug build:

```sh
make -C build/projects config=debug_x64
```

### 5. Build 32-bit Linux

```sh
make -C build/projects config=release_x86
```

Debug build:

```sh
make -C build/projects config=debug_x86
```

Linux outputs:

```text
bin/linux/x86/Debug/fluxer04dbg32.so
bin/linux/x64/Debug/fluxer04dbg64.so
bin/linux/x86/Release/fluxer04rel32.so
bin/linux/x64/Release/fluxer04rel64.so
```

The curl library itself is static inside the plugin. Linux still uses the system OpenSSL and glibc runtime libraries. Producing a completely dependency-free glibc plugin would require vendoring and maintaining a TLS stack as well; it is not equivalent to Windows Schannel, which is already part of the operating system.

## Project structure

```text
include/fluxer_connector.h  asynchronous native connector interface
include/squirrel/           SQHost2 and Squirrel headers
include/vcmp/               VC:MP plugin SDK
src/fluxer_connector.cpp    REST and Gateway transport
src/squirrel_module.cpp     Squirrel API and callback dispatch
src/console_log.cpp         colored server-console logging
vendor/cjson/               vendored JSON parser
vendor/curl/                vendored curl 8.21.0 source
premake/build-curl.ps1      automatic Windows static curl build
premake/build-curl.sh       automatic Linux static curl build
premake/win-build.bat       Visual Studio 2026 solution generator
premake5.lua                Windows/Linux build definition
```