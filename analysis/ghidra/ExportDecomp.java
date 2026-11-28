// Decompile every function and write the C pseudo-code into per-module files.
// args: <outputDir> [functions.tsv] [prototypes.h]
//   functions.tsv : hex rva <TAB> module <TAB> name (optional; "-" = no name)
//   prototypes.h  : optional C prototypes applied before decompiling
// Also emits <functions.tsv dir>\functions_discovered.tsv with every function Ghidra found.
import ghidra.app.decompiler.DecompInterface;
import ghidra.app.decompiler.DecompileOptions;
import ghidra.app.decompiler.DecompileResults;
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.data.FunctionDefinition;
import ghidra.program.model.listing.Function;
import ghidra.program.model.listing.FunctionIterator;
import ghidra.program.model.symbol.SourceType;
import ghidra.util.task.ConsoleTaskMonitor;

import java.io.BufferedReader;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.InputStreamReader;
import java.io.OutputStreamWriter;
import java.io.PrintWriter;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Map;
import java.util.TreeMap;

public class ExportDecomp extends GhidraScript {
    @Override
    public void run() throws Exception {
        String[] args = getScriptArgs();
        if (args.length == 0) {
            println("ExportDecomp: need output directory argument");
            return;
        }
        File outDir = new File(args[0]);
        outDir.mkdirs();
        Address base = currentProgram.getImageBase();

        Map<Long, String[]> map = new HashMap<Long, String[]>();
        File tsv = args.length > 1 ? new File(args[1]) : null;
        int inputRows = 0;
        if (tsv != null && tsv.isFile()) {
            BufferedReader br = new BufferedReader(new InputStreamReader(new FileInputStream(tsv), "UTF-8"));
            String line;
            while ((line = br.readLine()) != null) {
                if (line.isEmpty() || line.startsWith("#")) continue;
                String[] p = line.split("\t");
                try {
                    map.put(Long.parseLong(p[0].trim(), 16), new String[] {
                        p.length > 1 ? p[1].trim() : "unknown",
                        p.length > 2 ? p[2].trim() : "-" });
                    inputRows++;
                } catch (Exception ex) { /* tolerate a malformed row */ }
            }
            br.close();
        } else {
            println("ExportDecomp: no usable function table (" + (tsv == null ? "no argument" : tsv) + ")");
        }

        // optional prototypes, plain C, one per line:  <hex rva>|<prototype>;
        if (args.length > 2 && new File(args[2]).isFile()) {
            ghidra.app.util.cparser.C.CParser cp = new ghidra.app.util.cparser.C.CParser(currentProgram.getDataTypeManager());
            BufferedReader pr = new BufferedReader(new InputStreamReader(new FileInputStream(args[2]), "UTF-8"));
            String line;
            int applied = 0;
            while ((line = pr.readLine()) != null) {
                if (line.isEmpty() || line.startsWith("#")) continue;
                String[] p = line.split("\\|", 2);
                try {
                    Function f = getFunctionAt(base.add(Long.parseLong(p[0].trim(), 16)));
                    if (f == null) { println("proto: no function at " + p[0]); continue; }
                    Object dt = cp.parse(p[1].trim());
                    if (dt instanceof FunctionDefinition) {
                        ghidra.app.cmd.function.ApplyFunctionSignatureCmd cmd =
                            new ghidra.app.cmd.function.ApplyFunctionSignatureCmd(
                                f.getEntryPoint(), (FunctionDefinition) dt, SourceType.USER_DEFINED);
                        if (cmd.applyTo(currentProgram, monitor)) applied++;
                    }
                } catch (Exception ex) {
                    println("proto failed for " + p[0] + ": " + ex.getMessage());
                }
            }
            pr.close();
            println("prototypes applied: " + applied);
        }

        DecompInterface ifc = new DecompInterface();
        DecompileOptions opts = new DecompileOptions();
        ifc.setOptions(opts);
        ifc.setSimplificationStyle("decompile");
        ifc.openProgram(currentProgram);

        TreeMap<String, List<Function>> byModule = new TreeMap<String, List<Function>>();
        TreeMap<Long, String[]> discovered = new TreeMap<Long, String[]>();
        FunctionIterator it = currentProgram.getFunctionManager().getFunctions(true);
        int total = 0;
        while (it.hasNext()) {
            Function f = it.next();
            if (f.isExternal() || f.isThunk()) continue;
            long rva = f.getEntryPoint().getOffset() - base.getOffset();
            String[] info = map.get(rva);
            String module = info != null ? info[0] : "unknown";
            String name = info != null && !info[1].equals("-") ? info[1] : f.getName();
            String[] row = new String[] { module, name };
            discovered.put(rva, row);
            List<Function> l = byModule.get(module);
            if (l == null) byModule.put(module, l = new ArrayList<Function>());
            l.add(f);
        }

        int failed = 0;
        for (Map.Entry<String, List<Function>> e : byModule.entrySet()) {
            String module = e.getKey().replaceAll("[^A-Za-z0-9_.-]", "_");
            PrintWriter w = new PrintWriter(new OutputStreamWriter(
                new FileOutputStream(new File(outDir, module + ".c")), StandardCharsets.UTF_8));
            w.println("// #### module: " + e.getKey() + "   (" + e.getValue().size() + " functions) ####");
            for (Function f : e.getValue()) {
                long rva = f.getEntryPoint().getOffset() - base.getOffset();
                long size = f.getBody().getNumAddresses();
                w.println();
                w.println("// ===== " + String.format("sub_%05X", rva) + "  " + f.getName() + "  size=" + size +
                        (f.hasVarArgs() ? "  [varargs]" : "") + " =====");
                total++;
                DecompileResults res = ifc.decompileFunction(f, 120, new ConsoleTaskMonitor());
                if (res != null && res.decompileCompleted()) {
                    w.println(res.getDecompiledFunction().getC());
                } else {
                    failed++;
                    w.println("// DECOMPILE FAILED: " + (res != null ? res.getErrorMessage() : "null"));
                }
                if (total % 100 == 0) { println("decompiled " + total); }
            }
            w.close();
        }
        ifc.dispose();

        // Emit the full discovered table so later passes can name/group functions.
        File outTsv = new File(outDir, "functions_discovered.tsv");
        if (tsv != null) {
            File dir = tsv.getAbsoluteFile().getParentFile();
            if (dir != null) outTsv = new File(dir, "functions_discovered.tsv");
        }
        PrintWriter tw = new PrintWriter(new OutputStreamWriter(new FileOutputStream(outTsv), StandardCharsets.UTF_8));
        tw.println("# rva\tmodule\tname  (discovered by Ghidra; rename/edit and copy to functions.tsv)");
        for (Map.Entry<Long, String[]> e : discovered.entrySet()) {
            tw.println(String.format("%05X", e.getKey()) + "\t" + e.getValue()[0] + "\t" + e.getValue()[1]);
        }
        tw.close();
        // Seed functions.tsv when it was missing/empty so the next pass has a table.
        if (tsv != null && inputRows == 0) {
            PrintWriter sw = new PrintWriter(new OutputStreamWriter(new FileOutputStream(tsv), StandardCharsets.UTF_8));
            sw.println("# rva\tmodule\tname  (generated by Ghidra; edit names here and re-run -Export)");
            for (Map.Entry<Long, String[]> e : discovered.entrySet()) {
                sw.println(String.format("%05X", e.getKey()) + "\t" + e.getValue()[0] + "\t" + e.getValue()[1]);
            }
            sw.close();
            println("ExportDecomp: wrote " + discovered.size() + " rows to " + tsv);
        }
        println("ExportDecomp: " + total + " functions, " + failed + " failed, " + byModule.size() + " modules");
    }
}
