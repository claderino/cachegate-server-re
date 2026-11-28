// Apply a recovered function table (rva <TAB> module <TAB> name) to the Ghidra program.
// args: [functions.tsv]   -- missing file, missing arg or empty table is a no-op.
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.listing.Function;
import ghidra.program.model.symbol.SourceType;

import java.io.BufferedReader;
import java.io.File;
import java.io.FileInputStream;
import java.io.InputStreamReader;

public class ApplyNames extends GhidraScript {
    @Override
    public void run() throws Exception {
        String[] args = getScriptArgs();
        if (args.length == 0 || !new File(args[0]).isFile()) {
            println("ApplyNames: no function table supplied (or file missing) -- skipping");
            return;
        }
        Address base = currentProgram.getImageBase();
        BufferedReader br = new BufferedReader(new InputStreamReader(new FileInputStream(args[0]), "UTF-8"));
        String line;
        int created = 0, named = 0, failed = 0;
        // accepts "rva <TAB> name" or "rva <TAB> module <TAB> name" ("-" = no name)
        while ((line = br.readLine()) != null) {
            if (line.isEmpty() || line.startsWith("#")) continue;
            String[] p = line.split("\t");
            try {
                Address a = base.add(Long.parseLong(p[0].trim(), 16));
                String name = p.length > 2 ? p[2].trim() : (p.length > 1 ? p[1].trim() : "-");
                if (name.equals("-") || name.isEmpty()) name = null;
                Function f = getFunctionAt(a);
                if (f == null) {
                    f = createFunction(a, name);
                    if (f != null) created++;
                }
                if (f == null) { failed++; continue; }
                if (name != null) {
                    try {
                        f.setName(name, SourceType.USER_DEFINED);
                        named++;
                    } catch (Exception e) {
                        try {
                            f.setName(name + "_" + a.toString(), SourceType.USER_DEFINED);
                            named++;
                        } catch (Exception e2) {
                            failed++;
                        }
                    }
                }
            } catch (Exception ex) {
                failed++;
            }
        }
        br.close();
        println("ApplyNames: created " + created + ", named " + named + ", failed " + failed);
    }
}
