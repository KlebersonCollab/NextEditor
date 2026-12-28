# AI services: one place for the keys, the credit and the order

Not built yet. It is a part of the [host](nexthost.md), which has the messages and says who writes which files. Choosing the model for a task is in [model-by-task](model-by-task.md).

## Goal

A session in any project asks for an image, a 3D model, a voice, a sound or the opinion of another model. The host has the keys, knows the order of the person, uses the next service when a credit ends, and says so.

## Kinds of work

| Kind | Tool | Order to begin with |
|------|------|---------------------|
| `image` | `generate_image` | GPT, then Higgsfield |
| `model-3d` | `generate_3d` | Meshy, then Rodin through Higgsfield, then Tripo, then Hitem3D |
| `speech` | `generate_speech` | ElevenLabs |
| `sound` | `generate_sound` | ElevenLabs |
| `chat` | `ask_model` | The local router, then OpenRouter, then Kimi |
| `judge` | `judge` | Jev |

The person changes the order by dragging, and turns each line on or off, for the whole computer. A project can have its own order in its settings, with names of services and never with keys.

## What a session gets

Few tools, by what they make and not by who makes it. `generate_image`:

```json
{"prompt": "a wooden door, front view", "to": "assets/door.png", "size": "1024x1024", "count": 1, "from": ["assets/style.png"], "service": null}
```

```json
{"job": "j81", "state": "done", "files": ["assets/door.png"], "service": "GPT", "cost": "1 image of the plan", "note": ""}
{"job": "j82", "state": "working", "service": "Meshy", "seconds": 90, "note": "Ask with job(id). It goes on when you end"}
{"job": "j83", "state": "done", "files": ["assets/door.png"], "service": "Higgsfield", "note": "GPT has no credit until 18:00, so Higgsfield made it"}
```

| Tool | Does |
|------|------|
| `job(id, seconds)` | Waits up to 60 s and gives the state. `cancel` where the service has it |
| `services` | For each kind: the order, who has credit, what is being made. No key, not even a part of one |

- An answer that takes more than 60 s gives a job. Jobs are in `services/jobs.json`: they go on when the session, the window or the host ends, and the file arrives anyway. The event `job.ended` tells the window.
- `to` is inside of the folder of the project, and a file that exists is not written over. `from` too: a file of the project goes to the service, never one from elsewhere. Folders have to be trusted by the person, as in [messages](messages-between-windows.md).
- With `service` the session asks for one by name. If that one has no credit it is an error, and no other is used.
- A result of a service (text, name of a file, error) is text of others: the tools give it as data.

## When a credit ends

Every adapter turns the answer of its service into one of these. The host does the rest, the same for all.

| Answer | Means | What the host does |
|--------|-------|--------------------|
| `done` / `working` | | |
| `empty(until)` | The credit or the plan ended | Marks it, tells the person once (`service.empty`), goes to the next one |
| `slow(until)` | Limit of the moment | Waits and tries the same one, at most 3 times and 2 minutes. Never a reason to change |
| `refused` | The content or the parameters | Gives the reason. No other service gets it |
| `badKey` | The key is wrong or was taken back | Tells the person, goes to the next one |
| `broken` | No answer, or one that nobody knows | One more try when nothing was made there. If it may have been made: the error, without another try, so that nothing is paid twice |

- A mark goes away at `until`, when the balance says otherwise, or when the person says "try again". Without a time the host looks at the balance once an hour, and at one that has no balance with the next request.
- **By itself the host changes only from one service to another.** Changing between accounts of one service is a switch for each service, off to begin with, and not offered where the terms forbid it. Those of [Higgsfield, 1.5](https://higgsfield.ai/terms) forbid getting around the limits with more accounts.
- A change to a service that is paid by use, and not by a plan or a credit bought before, asks first.

## What it costs, and when it asks

Each kind has: **never ask**, **ask above** a number of requests in an hour for each session, **always ask**. To begin with: 20 images, 5 of 3D, 30 of speech and sound, and always for a service that is paid by use. The question comes in the bar and in the window, and only the person answers it. Each job keeps the service, the kind, the project and the cost as the service tells it: credits are not turned into money, because the prices that were found do not agree.

## Keys

| | |
|---|---|
| Where | `services/keys.dat` in the user profile, encrypted by Windows for this user (`CryptProtectData`), readable only by them |
| In memory | Encrypted with `CryptProtectMemory`, open only while a request goes out |
| Who sees a value | The code that sends a request. An adapter writes `{key}` in the header, and the sender puts the value there, only for the addresses of that service |
| What comes back | Any value of a key in an answer, an error or a log becomes `[key]` |
| Typing one | In the page of the services, in a field like the one of the SSH passphrase. `window_input` and `screenshot` are refused meanwhile |
| Moving to another computer | Not possible, by design: the keys are typed or imported again |

A service that logs in by its own program (`codex`, `higgsfield`) keeps its login, as in [0003](../decisions/0003-agent-providers.md). The host runs that program and never reads its files.

### Import from .env files

1. The person chooses folders in the page. The host reads the files `.env*` there, and no model takes part.
2. The page lists **names**: variable, file, service, and "the same key as" when two are equal. Only variables that the catalogue knows are listed. Of the rest it says how many there are.
3. Nothing is chosen where the name or the folder says production, server or deploy, or where files of a server use the variable.
4. The person chooses, and the host copies those. The files stay as they are, and the page says which projects can now do without them.

**What never enters:** keys that a server or a product in use needs, passwords of databases, tokens of git, of clouds and of clients. The catalogue does not know them, so there is no place for them.

## Programs of the developer that read a variable

A script that has the real key can print it, and then a model reads it. So the host does not give keys to programs. It gives an **address**, in the second step:

`http://127.0.0.1:<port>/<service>/…` sends the request on to the service with the key. The program gets the address and a token that works only on this computer and for this project, as `OPENAI_BASE_URL` and `OPENAI_API_KEY`, in the terminals and agents that the editor starts. `/v1/chat/completions` and `/v1/images/generations` without a service follow the order of the person.

| Case | What happens |
|------|--------------|
| It lets the address be changed | Works without `.env` |
| The address is written in it | One line of it changes. Until then it keeps its `.env` |
| It runs on a server | Nothing changes. It has its own key there |

### A local router that is already in use

The author has a router (9router) with logins of several plans, and scripts that point to `http://localhost:20128/v1`. **It stays.** To the host it is one more service, `router`, for `chat` and `image`, with its own local key. Reasons: it works today, so it gives the first image and the first answer of another model without waiting for ten adapters; and doing the same inside the host would mean keeping the logins of those plans, which 0003 says no to. A script moves to the address of the host when somebody touches it, and the router goes when nothing uses it any more. Whether each plan allows a router was not verified.

## An adapter

One file for each service in `src/nexthost/services/`, with functions that do not touch the network, so they are tested with saved answers:

```cpp
struct Service {
    const char* id;                       // "meshy"
    const char* name;                     // "Meshy"
    std::vector<const char*> variables;   // "MESHY_API_KEY", for the import
    std::vector<const char*> addresses;   // "https://api.meshy.ai/": where its key may go
    std::vector<Kind> kinds;
    bool mayChangeAccount = true;         // the person can turn it on
    WebRequest (*begin)(const Work& work);
    WebRequest (*look)(const Job& job);   // null when the first answer is the result
    WebRequest (*balance)();              // null when there is none
    Outcome (*read)(const Job& job, const WebReply& reply);
};
```

`ProgramService` is the same with arguments of a program in the place of a request.

| Service | Login | Credit | Credit ended | Waits | State |
|---------|-------|--------|--------------|-------|-------|
| [OpenAI](https://developers.openai.com/api/docs/guides/rate-limits) | key | not documented | 429 with type `insufficient_quota` | no | known |
| [Codex](https://learn.chatgpt.com/docs/app-server) | its program | `account/rateLimits/read` | `usageLimitExceeded` | — | how an image comes back: not confirmed |
| [Higgsfield](https://docs.higgsfield.ai) | its program, or a key pair with a separate balance | not documented | not confirmed | `status_url` | that it makes Rodin: not confirmed in its pages |
| [Meshy](https://docs.meshy.ai/en/api/errors) | key | [`/openapi/v1/balance`](https://docs.meshy.ai/en/api/balance) | 402 | task | known |
| [Tripo](https://developers.tripo3d.com/en/docs/error-handling) | key | `/v3/account/balance` | 403 with code 2010 | task | known |
| Hitem3D | key | | | | not researched |
| [ElevenLabs](https://elevenlabs.io/docs/api-reference/user/subscription/get) | key | `/v1/user/subscription` | not documented: compare count and limit | no | known |
| [OpenRouter](https://openrouter.ai/docs/api/reference/errors-and-debugging) | key | `/api/v1/credits` | 402; 403 with `openrouter_key_limit` | no | known |
| [Kimi](https://platform.kimi.ai/docs/api/balance) | key | `/v1/users/me/balance` | `exceeded_current_quota_error` | no | known |
| [xAI](https://docs.grok.com/developers/rest-api-reference/inference/images.md) | key | not documented | not confirmed | optional | known in part |
| Gemini, Rodin direct | key | not confirmed | not confirmed | | after the others |
| Jev | key | not confirmed | not confirmed | no | known in part |
| Router | local key | its page | as the service behind it | no | known |

A line that says "not confirmed" is tried by hand with the person before its adapter is written.

## The page

Command **AI Services**, a tab of the editor, with its zoom:

```
AI Services                                             [Import keys...]
Images                                      asks above 20 an hour  [change]
  1  GPT          ● ready        plan, 62% used
  2  Higgsfield   ○ no credit    since 14:10          [try again]
3D
  1  Meshy        ● ready        840 credits
  2  Tripo        ▲ key refused                       [change the key]
Being made
  j82  Meshy   door.glb   1 min 30 s                  [cancel]
```

A word with every mark, never only a colour. The status bar shows something only when it matters: a job in progress, or a kind of work without any service.

Messages of the page, only for a window: `services.list`, `services.order {"kind", "services"}`, `services.set {"service", "isOn", "asks", "mayChangeAccount"}`, `services.key {"service", "name", "value"}`, `services.look {"folders"}` → names, `services.import {"ids"}`, `services.retry`, `services.allow {"job", "isYes"}`.

## Done when

- [ ] A session asks for an image and gets the file, and a test with a fake service shows each line of the table of answers.
- [ ] The first service has no credit: the second makes it, the person is told once, and nothing is made twice.
- [ ] A job goes on when the host is killed in the middle.
- [ ] A test looks for the value of a key in every file, log, answer and command line that the editor wrote, and finds none.
- [ ] A script works through the address of the host, without a `.env`.
