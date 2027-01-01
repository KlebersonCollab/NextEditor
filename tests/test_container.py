"""Checks what the editor makes of devcontainer.json (docs/specs/remote-machines.md, Containers).

In this folder: python -m unittest test_container
"""
import json
import subprocess
import sys
import unittest

from editor import FOLDERS, ROOT, FolderTest

sys.path.insert(0, str(ROOT / "scripts"))
from tools import find_zig

SOURCES = ["tests/container_probe.cpp", "src/machines/devcontainer.cpp", "src/machines/docker.cpp", "src/platform/files.cpp", "src/platform/process.cpp"]
FLAGS = ["-target", "x86_64-windows-gnu", "-std=c++23", "-O1", "-DUNICODE", "-D_UNICODE", "-DNOMINMAX", "-DWIN32_LEAN_AND_MEAN", "-Isrc", "-isystem", "thirdparty/nlohmann", "-luser32", "-lshell32", "-lole32", "-ladvapi32"]
RUNS, SEES, DOCKER, VARIABLE = "runs here, not in the container", "sees a folder of this PC", "controls Docker, and so this PC", "takes a variable of this PC"
RIGHTS, RIGHT, PROTECTS, STARTS = "has all the rights of the computer of Docker", "gets a right over Linux", "changes what protects this PC", "changes how Docker starts it"
BUILDS, GIVES, SHARES, SOME = "changes how Docker builds it", "gives a folder of this PC to the image", "uses a volume that other containers can have too", "sees something of this PC"
SOCKET = "/var/run/docker.sock"
# 30 invented files: the text, what reaches out of it, and words that are among the arguments of docker, or a value of the plan.
FILES = {
    "image": ('{"image": "debian:12"}', [], ["IMAGE", "--entrypoint"]),
    "comments and last commas": ('{ // one\n "image": "a//b", /* , } */ "containerEnv": {"A": "x,}", },\n}', [], ["A=x,}"]),
    "mark at the start": ('\ufeff{"image": "a"}', [], []),
    "name": ('{"name": "Tower ${localWorkspaceFolderBasename}", "image": "a"}', [], {"name": "Tower project"}),
    "folder": ('{"image": "a", "workspaceFolder": "/src", "workspaceMount": "source=${localWorkspaceFolder},target=/src,type=bind"}', [], {"folder": "/src"}),
    "no mount": ('{"image": "a", "workspaceFolder": "/", "workspaceMount": ""}', [], {"folder": "/"}),
    "variables of the folder": ('{"image": "a", "containerEnv": {"AT": "${containerWorkspaceFolder}/x", "ID": "${devcontainerId}", "NO": "${what}"}}', [], ["AT=/workspaces/project/x", "ID=id0", "NO=${what}"]),
    "variable of the PC": ('{"image": "a", "containerEnv": {"K": "${localEnv:SECRET}"}}', [[VARIABLE, "SECRET", False]], ["K=hush"]),
    "variable with a standard": ('{"image": "a", "containerEnv": {"K": "${localEnv:NONE:http://a}"}}', [[VARIABLE, "NONE", False]], ["K=http://a"]),
    "old name of a variable": ('{"image": "a", "remoteEnv": {"K": "${env:SECRET}"}}', [[VARIABLE, "SECRET", False]], {"remoteEnv": {"K": "hush"}}),
    "variable of the container": ('{"image": "a", "remoteEnv": {"PATH": "${containerEnv:PATH}:/x", "GONE": null}}', [], {"remoteEnv": {"GONE": None, "PATH": "/usr/bin:/x"}}),
    "command here": ('{"image": "a", "initializeCommand": "npm run prepare"}', [[RUNS, 'initializeCommand: "npm run prepare"', False]], {"commands": [["initializeCommand", "npm run prepare"]]}),
    "commands inside": ('{"image": "a", "postStartCommand": "c", "onCreateCommand": ["a", "b"], "postCreateCommand": {"x": "1", "y": ["2"]}}', [], {"commands": [["onCreateCommand", ["a", "b"]], ["postCreateCommand", {"x": "1", "y": ["2"]}], ["postStartCommand", "c"]]}),
    "folder of the person": ('{"image": "a", "mounts": ["source=${localEnv:HOME}/.aws,target=/aws,type=bind"]}', [[VARIABLE, "HOME", False], [SEES, "${localEnv:HOME}/.aws", False]], ["source=D:/own-home/.aws,target=/aws,type=bind"]),
    "folder of the project": ('{"image": "a", "mounts": [{"source": "${localWorkspaceFolder}/data", "target": "/data", "type": "bind"}]}', [], []),
    "out by dots": ('{"image": "a", "mounts": ["type=bind,source=${localWorkspaceFolder}/../other,target=/o"]}', [[SEES, "${localWorkspaceFolder}/../other", False]], []),
    "socket": (f'{{"image": "a", "mounts": ["type=bind,source={SOCKET},target={SOCKET}"]}}', [[DOCKER, SOCKET, False]], []),
    "own volume": ('{"image": "a", "mounts": ["type=volume,source=m-${devcontainerId},target=/m"]}', [], ["type=volume,source=m-id0,target=/m"]),
    "shared volume": ('{"image": "a", "mounts": ["type=volume,source=all,target=/m"]}', [[SHARES, "all", False]], []),
    "volume that is a folder": ('{"image": "a", "mounts": ["type=volume,source=x-${devcontainerId},target=/m,volume-opt=device=/c"]}', [[SOME, "type=volume,source=x-${devcontainerId},target=/m,volume-opt=device=/c", False]], []),
    "comma in a mount": ('{"image": "a", "mounts": [{"type": "volume", "source": "x-${devcontainerId}", "target": "/m,source=/c"}]}', [[SOME, "type=volume,source=x-${devcontainerId},target=/m,source=/c", False]], []),
    "rights": ('{"image": "a", "privileged": true, "capAdd": ["SYS_PTRACE"], "securityOpt": ["seccomp=unconfined"]}', [[RIGHTS, "privileged: true", False], [RIGHT, "capAdd: SYS_PTRACE", False], [PROTECTS, "securityOpt: seccomp=unconfined", False]], ["--privileged", "SYS_PTRACE"]),
    "harmless arguments": ('{"image": "a", "init": true, "runArgs": ["--memory", "2g", "--cpus=2", "-e", "A=b"]}', [], ["--memory", "2g", "--cpus=2", "--init"]),
    "arguments that reach": ('{"image": "a", "runArgs": ["--network=host", "-v", "/:/pc", "--env", "SECRET", "--pid", "host", "-p=80:80"]}',
                             [[STARTS, "runArgs: --network=host", False], [STARTS, "runArgs: -v /:/pc", False], [STARTS, "runArgs: --env SECRET", False], [STARTS, "runArgs: --pid host", False], [STARTS, "runArgs: -p=80:80", False]], ["--network=host"]),
    "image among the arguments": ('{"image": "a", "runArgs": ["--init", "evil"]}', None, 'runArgs has "evil", which belongs to no option'),
    "image as an option": ('{"image": "-v/:/pc"}', None, 'The image "-v/:/pc" has no right name'),
    "build": ('{"build": {"dockerfile": "Dockerfile", "context": "..", "target": "dev", "args": {"V": "1"}, "cacheFrom": "x/y:z", "options": ["--pull", "--network=host"]}}', [[BUILDS, "build.options: --network=host", False]], {"build": ["--target", "dev", "V=1", "x/y:z", "--pull"]}),
    "build from outside": ('{"dockerFile": "Dockerfile", "context": "../.."}', [[GIVES, "../..", False]], []),
    "compose": ('{"dockerComposeFile": "c.yml", "service": "a"}', None, "This project uses Docker Compose, which NextEditor cannot start yet."),
    "features and unknown": ('{"image": "a", "features": {"node": {}}, "xyz": 1, "shutdownAction": "none", "waitFor": "postCreateCommand", "overrideCommand": false}', [], {"features": ["node"], "notUsed": ["xyz"], "stops": False, "waitFor": "postCreateCommand"}),
}


class ReadTest(FolderTest):
    @classmethod
    def setUpClass(cls):
        super().setUpClass()
        FOLDERS.mkdir(parents=True, exist_ok=True)
        cls.probe = FOLDERS / "container_probe.exe"
        subprocess.run([find_zig(), "c++", *FLAGS[:9], *SOURCES, *FLAGS[9:], "-o", cls.probe], cwd=ROOT, check=True)

    def ask(self, question):
        self.write("question.json", json.dumps(question))
        return json.loads(subprocess.run([self.probe, self.folder / "question.json"], capture_output=True, check=True, encoding="utf-8").stdout)

    def read(self, text, label="", withoutFile=False, withoutImage=False):
        self.write("project/.devcontainer/devcontainer.json", text)
        project = self.folder / "project"
        return self.ask({"project": project.as_posix(), "file": (project / ".devcontainer/devcontainer.json").as_posix(), "label": label if isinstance(label, str) else json.dumps(label),
                         "variables": {"SECRET": "hush", "HOME": "D:/own-home"}, "withoutFile": withoutFile, "withoutImage": withoutImage})

    def test_thirty_files_are_read_as_the_reference_says(self):
        self.assertEqual(len(FILES), 30)
        for name, (text, reaches, has) in FILES.items():
            with self.subTest(name):
                plan = self.read(text)
                if reaches is None:
                    self.assertEqual(plan["problem"], has)
                    continue
                self.assertEqual((plan["problem"], plan["reaches"]), ("", reaches))
                for key, value in has.items() if isinstance(has, dict) else [("create", has)]:
                    if key in ("create", "build"):
                        self.assertLessEqual(set(value), set(plan[key]))
                    else:
                        self.assertEqual(plan[key], value)

    def test_without_what_reaches_out_none_of_it_is_left(self):
        for name, (text, reaches, _) in FILES.items():
            if not reaches or name == "build from outside":
                continue
            with self.subTest(name):
                plan = self.read(text, withoutFile=True)
                said = json.dumps([plan["create"], plan["commands"], plan["remoteEnv"], plan["build"]])
                for bad in ("hush", "own-home", "npm run prepare", "other", "docker.sock", "source=all", "volume-opt", "source=/c", "--privileged", "SYS_PTRACE", "seccomp", "host", "/:/pc", "80:80"):
                    self.assertNotIn(bad, said)
                self.assertEqual((plan["problem"], plan["reaches"]), ("", reaches))  # the question can be asked again

    def test_the_label_of_the_image_is_merged_and_asked_about(self):
        label = [{"privileged": True, "remoteUser": "node", "capAdd": ["A"], "containerEnv": {"X": "image", "Y": "image"}, "postCreateCommand": "first", "mounts": [f"type=bind,source={SOCKET},target=/s"], "entrypoint": "/begin"},
                 {"initializeCommand": "calc", "containerEnv": {"Z": "${localEnv:SECRET}"}, "unknown": 1}]
        text = '{"image": "a", "containerEnv": {"X": "file"}, "postCreateCommand": "second", "capAdd": ["A"]}'
        plan = self.read(text, label)
        self.assertEqual(plan["reaches"], [[DOCKER, SOCKET, True], [RIGHTS, "privileged: true", True], [RIGHT, "capAdd: A", True], [VARIABLE, "SECRET", True], [RIGHT, "capAdd: A", False]])
        self.assertEqual((plan["commands"], plan["remoteUser"], plan["notUsed"]), ([["postCreateCommand", "first"], ["postCreateCommand", "second"]], "node", []))
        self.assertLessEqual({"X=file", "Y=image", "Z=hush", "--privileged"}, set(plan["create"]))
        self.assertEqual(plan["create"].count("A"), 1)
        self.assertIn("/begin\nexec", plan["create"][plan["create"].index("-c") + 1])
        without = json.dumps(self.read(text, label, withoutImage=True)["create"])
        self.assertFalse([bad for bad in ("hush", "docker.sock", "--privileged") if bad in without])
        self.assertTrue(self.read(text, "{no")["problem"].startswith("The label devcontainer.metadata of the image: "))

    def test_our_label_comes_after_those_of_the_file(self):
        create = self.read('{"image": "a", "runArgs": ["--label", "nexteditor.project=1"]}')["create"]
        self.assertGreater(create.index("nexteditor.project=7"), create.index("nexteditor.project=1"))

    def test_docker_of_another_computer_is_refused(self):
        def look(host):
            return self.ask({"context": json.dumps([{"Name": "build-server", "Endpoints": {"docker": {"Host": host}}}])})["problem"]
        self.assertEqual(look("npipe:////./pipe/dockerDesktopLinuxEngine"), "")
        for host in ("ssh://someone@build", "tcp://127.0.0.1:2375", "npipe:////other/pipe/docker_engine"):
            self.assertEqual(look(host), "Docker is set to another computer (context build-server).")
        self.assertNotEqual(self.ask({"context": "nothing"})["problem"], "")


if __name__ == "__main__":
    unittest.main()
