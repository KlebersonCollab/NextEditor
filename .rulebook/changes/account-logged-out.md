---
type: added
---
- **A lost login is handled as a limit:** when Claude Code refuses a message because the login of the account is not good any more, the conversation goes on from where it stopped with the account of the list that has the most room, and a notice says which one was logged out. This is the same switch as for the limit, so with it off nothing changes by itself: a card offers the login, the other accounts and another try. An account whose login was lost is not chosen again until there is a new login, "Look again" or a good answer. A problem of the network or of a busy service changes nothing. A limit or a lost login that comes while Claude goes on by itself, as after an agent, is handled too.
- **Messages in the queue wait after a change of account:** they go when the request that goes on there has ended well. Claude Code can ask first if the conversation may go on with another login and takes the next message for the yes, so only the person answers that.
