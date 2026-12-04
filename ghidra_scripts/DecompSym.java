// Decompile functions by symbol name.
//@category Analysis

import ghidra.app.script.GhidraScript;
import ghidra.app.decompiler.DecompInterface;
import ghidra.app.decompiler.DecompileResults;
import ghidra.program.model.address.Address;
import ghidra.program.model.listing.Function;
import ghidra.program.model.symbol.Symbol;
import ghidra.program.model.symbol.SymbolIterator;

public class DecompSym extends GhidraScript {

	@Override
	public void run() throws Exception {
		DecompInterface di = new DecompInterface();
		di.openProgram(currentProgram);
		println("image base: " + currentProgram.getImageBase());

		for (String name : getScriptArgs()) {
			println("");
			println("########## " + name + " ##########");
			Address addr = null;
			SymbolIterator it = currentProgram.getSymbolTable().getSymbols(name);
			while (it.hasNext()) {
				Symbol s = it.next();
				if (s.getAddress() != null && s.getAddress().getOffset() != 0) {
					addr = s.getAddress();
					break;
				}
			}
			if (addr == null) {
				println("!! symbol not found");
				continue;
			}
			println("symbol addr: " + addr);

			Function f = getFunctionAt(addr);
			if (f == null) {
				f = getFunctionContaining(addr);
			}
			if (f == null) {
				println("!! no function");
				continue;
			}
			println("function: " + f.getName() + " " + f.getEntryPoint() + " body " +
				f.getBody().getMinAddress() + "-" + f.getBody().getMaxAddress());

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
		di.dispose();
	}
}
