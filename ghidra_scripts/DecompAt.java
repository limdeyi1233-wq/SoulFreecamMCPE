// Decompile the function at one or more addresses, disassembling on demand.
//@category Analysis

import ghidra.app.script.GhidraScript;
import ghidra.app.cmd.disassemble.DisassembleCommand;
import ghidra.app.decompiler.DecompInterface;
import ghidra.app.decompiler.DecompileResults;
import ghidra.program.model.address.Address;
import ghidra.program.model.listing.Function;
import ghidra.program.model.listing.Instruction;
import ghidra.program.model.symbol.Symbol;

public class DecompAt extends GhidraScript {

	@Override
	public void run() throws Exception {
		String[] args = getScriptArgs();
		if (args.length == 0) {
			println("usage: DecompAt.java <addr> [addr...]");
			return;
		}

		DecompInterface di = new DecompInterface();
		di.openProgram(currentProgram);

		for (String s : args) {
			Address a = toAddr(s);
			println("======================= " + a + " =======================");

			Symbol sym = getSymbolAt(a);
			println("symbol   : " + (sym == null ? "(none)" : sym.getName() + "  type=" + sym.getSymbolType()));

			Instruction ins = getInstructionAt(a);
			if (ins == null) {
				println("disassembling ...");
				DisassembleCommand cmd = new DisassembleCommand(a, null, true);
				cmd.applyTo(currentProgram, monitor);
				ins = getInstructionAt(a);
			}
			println("insn     : " + (ins == null ? "(failed)" : ins.toString()));

			if (ins != null) {
				Address[] flows = ins.getFlows();
				for (Address t : flows) {
					println("branch-> : " + t);
				}
			}

			Function f = getFunctionAt(a);
			if (f == null && ins != null) {
				f = createFunction(a, null);
				println("function : created -> " + (f == null ? "FAILED" : f.getName()));
			}
			else if (f != null) {
				println("function : existing " + f.getName());
			}

			if (f == null) {
				println("no function could be created at " + a);
				continue;
			}

			println("--- decompile " + f.getName() + " @ " + f.getEntryPoint() + " ---");
			DecompileResults res = di.decompileFunction(f, 180, monitor);
			if (res.decompileCompleted()) {
				println(res.getDecompiledFunction().getC());
			}
			else {
				println("DECOMPILE FAILED: " + res.getErrorMessage());
			}
		}
		di.dispose();
	}
}
