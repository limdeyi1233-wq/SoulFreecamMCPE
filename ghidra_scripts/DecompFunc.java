// Disassemble + decompile a function at a given entry address.
//@category Analysis

import ghidra.app.script.GhidraScript;
import ghidra.app.cmd.disassemble.DisassembleCommand;
import ghidra.app.decompiler.DecompInterface;
import ghidra.app.decompiler.DecompileResults;
import ghidra.program.model.address.Address;
import ghidra.program.model.listing.Function;
import ghidra.program.model.listing.FunctionIterator;
import ghidra.program.model.listing.FunctionManager;

public class DecompFunc extends GhidraScript {

	@Override
	public void run() throws Exception {
		FunctionManager fm = currentProgram.getFunctionManager();
		DecompInterface di = new DecompInterface();
		di.openProgram(currentProgram);

		for (String s : getScriptArgs()) {
			Address a = toAddr(s);
			println("### entry " + a);

			Function existing = fm.getFunctionAt(a);
			if (existing != null) {
				println("    removing existing function " + existing.getName());
				removeFunctionAt(a);
			}
			Function containing = fm.getFunctionContaining(a);
			if (containing != null) {
				println("    removing containing function " + containing.getName() + " @" + containing.getEntryPoint());
				removeFunctionAt(containing.getEntryPoint());
			}
			// remove any function starting just after the entry, so createFunction can extend into it
			boolean removed = true;
			while (removed) {
				removed = false;
				FunctionIterator fit = fm.getFunctions(a, true);
				while (fit.hasNext()) {
					Function g = fit.next();
					long off = g.getEntryPoint().subtract(a);
					if (off <= 0) {
						continue;
					}
					if (off < 0x200) {
						println("    removing trailing function " + g.getName() + " @" + g.getEntryPoint());
						removeFunctionAt(g.getEntryPoint());
						removed = true;
						break;
					}
					break;
				}
			}

			DisassembleCommand cmd = new DisassembleCommand(a, null, true);
			cmd.applyTo(currentProgram, monitor);
			Function f = createFunction(a, null);
			if (f == null) {
				println("    FAILED to create function");
				continue;
			}

			long count = f.getBody().getNumAddresses();
			println("    function " + f.getName() + "  body " + f.getBody().getMinAddress() + " - " +
				f.getBody().getMaxAddress() + "  (" + count + " bytes)");

			DecompileResults res = di.decompileFunction(f, 240, monitor);
			if (res.decompileCompleted()) {
				println("----- C BEGIN -----");
				println(res.getDecompiledFunction().getC());
				println("----- C END -----");
			}
			else {
				println("    DECOMPILE FAILED: " + res.getErrorMessage());
			}
		}
		di.dispose();
	}
}
