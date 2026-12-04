// Decompile with PLT stubs named, and follow a branch thunk if needed.
//@category Analysis

import ghidra.app.script.GhidraScript;
import ghidra.app.cmd.disassemble.DisassembleCommand;
import ghidra.app.decompiler.DecompInterface;
import ghidra.app.decompiler.DecompileResults;
import ghidra.program.model.address.Address;
import ghidra.program.model.listing.Function;
import ghidra.program.model.listing.Instruction;

public class DecompClean extends GhidraScript {

	private DecompInterface di;

	private void nameThunk(String addrStr, String name) throws Exception {
		Address a = toAddr(addrStr);
		Function f = getFunctionAt(a);
		if (f == null) {
			disassemble(a);
			f = createFunction(a, name);
		}
		else {
			f.setName(name, ghidra.program.model.symbol.SourceType.USER_DEFINED);
		}
		println("name: " + a + " -> " + (f == null ? "FAILED" : f.getName()));
	}

	private void decompile(String title, Address a) {
		println("");
		println("########## " + title + " @ " + a + " ##########");
		Function f = getFunctionAt(a);
		if (f == null) {
			DisassembleCommand c = new DisassembleCommand(a, null, true);
			c.applyTo(currentProgram, monitor);
			f = createFunction(a, null);
		}
		if (f == null) {
			println("!! no function at " + a);
			return;
		}
		println("function " + f.getName() + " body " + f.getBody().getMinAddress() + "-" +
			f.getBody().getMaxAddress());
		DecompileResults res = di.decompileFunction(f, 240, monitor);
		if (res.decompileCompleted()) {
			println("----- C BEGIN -----");
			println(res.getDecompiledFunction().getC());
			println("----- C END -----");
		}
		else {
			println("!! decompile failed: " + res.getErrorMessage());
		}
	}

	@Override
	public void run() throws Exception {
		di = new DecompInterface();
		di.openProgram(currentProgram);

		nameThunk("0x136d4250", "__cxa_guard_acquire");
		nameThunk("0x136d4260", "__cxa_guard_release");
		nameThunk("0x136d4460", "_Znwm");

		decompile("main target", toAddr("0xdaa61ec"));

		// alternate interpretation: raw file offset 0xdaa61f4 -> +0x100000 image base
		Address alt = toAddr("0xeaa61f4");
		println("");
		println("########## thunk check @ " + alt + " ##########");
		Instruction ins = getInstructionAt(alt);
		if (ins == null) {
			DisassembleCommand c = new DisassembleCommand(alt, null, true);
			c.applyTo(currentProgram, monitor);
			ins = getInstructionAt(alt);
		}
		println("insn: " + ins);
		if (ins != null) {
			Address[] flows = ins.getFlows();
			for (Address t : flows) {
				println("branch -> " + t);
				decompile("thunk target", t);
			}
		}
		di.dispose();
	}
}
