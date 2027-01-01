---
type: added
---
- A container whose `devcontainer.json` or image asks for the card (`hostRequirements.gpu`) gets it. When the NVIDIA card, WSL 2 or a driver of now is missing, the terminal says which one: the container does not start when it needs the card, and starts without it when the card is optional. The right click on the tab of a container is there also when it is the only terminal.
