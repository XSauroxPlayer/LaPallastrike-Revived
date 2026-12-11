// Labels a Blitz3D program linked by tools/blitz_link.py: names from symbols.tsv, functions at the func entries.
// Usage (headless preScript, the raw code.bin imported at 0x10000000 as x86:LE:32:default): -preScript ImportBlitz.java <symbols.tsv>
// @category Pallastrike
import ghidra.app.cmd.disassemble.DisassembleCommand;
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.address.AddressSet;
import ghidra.program.model.symbol.SourceType;

import java.io.BufferedReader;
import java.io.FileReader;

public class ImportBlitz extends GhidraScript {
    @Override
    protected void run() throws Exception {
        String path = getScriptArgs()[0];
        try (BufferedReader r = new BufferedReader(new FileReader(path))) {
            String line;
            while ((line = r.readLine()) != null) {
                String[] f = line.split("\t");
                Address a = toAddr(Long.parseLong(f[0], 16));
                String name = f[1].replaceAll("[^A-Za-z0-9_]", "_");
                createLabel(a, name, true, SourceType.IMPORTED);
                if (!f[2].equals("data")) {
                    new DisassembleCommand(new AddressSet(a), null, true).applyTo(currentProgram, monitor);
                    if (getFunctionAt(a) == null) createFunction(a, name);
                }
            }
        }
    }
}
