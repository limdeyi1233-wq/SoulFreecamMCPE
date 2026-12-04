// 扫描一段地址，按函数序言（stp x29,x30,[sp,#-N]!）建函数并全部反编译。
//@category Analysis

import ghidra.app.script.GhidraScript;
import ghidra.app.cmd.disassemble.DisassembleCommand;
import ghidra.app.decompiler.DecompInterface;
import ghidra.app.decompiler.DecompileResults;
import ghidra.program.model.address.Address;
import ghidra.program.model.listing.Function;

public class ScanRegion extends GhidraScript {

	@Override
	public void run() throws Exception {
		String[] args = getScriptArgs();
		long startOff = Long.parseUnsignedLong(args[0].replace("0x", ""), 16);
		long endOff = Long.parseUnsignedLong(args[1].replace("0x", ""), 16);
		int max = args.length > 2 ? Integer.parseInt(args[2]) : 80;

		DecompInterface di = new DecompInterface();
		di.openProgram(currentProgram);

		int found = 0;
		for (long off = startOff; off < endOff; off += 4) {
			Address a = toAddr(off);
			long w;
			try {
				w = ((long) getInt(a)) & 0xFFFFFFFFL;
			}
			catch (Exception e) {
				continue;
			}
			if ((w & 0xFFC07FFFL) != 0xA9807BFDL) {
				continue;
			}
			if (getFunctionAt(a) != null) {
				continue;
			}
			DisassembleCommand cmd = new DisassembleCommand(a, null, true);
			cmd.applyTo(currentProgram, monitor);
			Function f = createFunction(a, null);
			if (f == null) {
				continue;
			}
			found++;
			println("");
			println("===== FUNC " + a + " bytes=" + f.getBody().getNumAddresses() + " =====");
			DecompileResults res = di.decompileFunction(f, 120, monitor);
			if (res.decompileCompleted()) {
				println(res.getDecompiledFunction().getC());
			}
			else {
				println("!! decompile failed: " + res.getErrorMessage());
			}
			if (found >= max) {
				break;
			}
		}
		println("");
		println("TOTAL " + found);
		di.dispose();
	}
}
