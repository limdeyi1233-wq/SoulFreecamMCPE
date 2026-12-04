// Dump raw bytes + disassembly at given addresses.
//@category Analysis

import ghidra.app.script.GhidraScript;
import ghidra.app.cmd.disassemble.DisassembleCommand;
import ghidra.program.model.address.Address;
import ghidra.program.model.listing.Instruction;
import ghidra.program.model.mem.MemoryBlock;

public class DumpBytes extends GhidraScript {

	@Override
	public void run() throws Exception {
		println("image base: " + currentProgram.getImageBase());
		println("executable blocks:");
		for (MemoryBlock b : currentProgram.getMemory().getBlocks()) {
			if (b.isExecute()) {
				println("  " + b.getName() + "  start=" + b.getStart() + "  end=" + b.getEnd());
			}
		}

		for (String s : getScriptArgs()) {
			Address a = toAddr(s);
			StringBuilder sb = new StringBuilder();
			byte[] bytes = getBytes(a, 16);
			for (int i = 0; i < bytes.length; i++) {
				sb.append(String.format("%02x ", bytes[i] & 0xff));
			}
			println("== " + a + " bytes: " + sb);
			Instruction ins = getInstructionAt(a);
			if (ins == null) {
				DisassembleCommand cmd = new DisassembleCommand(a, null, false);
				cmd.applyTo(currentProgram, monitor);
				ins = getInstructionAt(a);
			}
			println("   insn: " + (ins == null ? "(failed)" : ins.toString()));
		}
	}
}
