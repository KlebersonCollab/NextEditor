# A model does work and writes text that nobody ordered, also after the rule was written
**Source**: manual
**Date**: 2027-01-02
**Technique**: coordination
**Check**: test_thrift.SilenceTest, test_providers test_another_program_is_told_once_to_be_silent; with the true Claude: zig-out/gate/true_silence.py
Cause: the rule stood only in files read once (CLAUDE.md, notes) and in --append-system-prompt, which Claude Code records on the first day of a conversation and sends unchanged at each resume (--system-prompt-snapshot on); agents never saw it. Fix: kSilence in src/agent/thrift.h, told by the editor with each message (hook UserPromptSubmit), to each agent (SubagentStart) and to other programs with the first message; no setting turns it off.