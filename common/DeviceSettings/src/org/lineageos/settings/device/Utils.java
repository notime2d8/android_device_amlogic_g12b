/*
* Copyright (C) 2020 The OmniROM Project
*
* This program is free software: you can redistribute it and/or modify
* it under the terms of the GNU General Public License as published by
* the Free Software Foundation, either version 2 of the License, or
* (at your option) any later version.
*
* This program is distributed in the hope that it will be useful,
* but WITHOUT ANY WARRANTY; without even the implied warranty of
* MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
* GNU General Public License for more details.
*
* You should have received a copy of the GNU General Public License
* along with this program. If not, see <http://www.gnu.org/licenses/>.
*
*/
package org.lineageos.settings.device;

import java.io.File;
import java.io.FileNotFoundException;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.BufferedReader;
import java.io.FileReader;

import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;

public class Utils {
    /**
     * True on devices with an HDMI output. Those install the HDMI CEC
     * feature file (common/hal/hdmi/device-hdmi.mk); the Go Ultra does not.
     */
    public static boolean hasHdmi(android.content.Context context) {
        return context.getPackageManager().hasSystemFeature("android.hardware.hdmi.cec");
    }


    /**
     * Write a string value to the specified file.
     * @param filename      The filename
     * @param value         The value
     */
    public static void writeValue(String filename, String value) {
        if (filename == null) {
            return;
        }
        try {
            FileOutputStream fos = new FileOutputStream(new File(filename));
            fos.write(value.getBytes());
            fos.flush();
            fos.close();
        } catch (FileNotFoundException e) {
            // ignore
        } catch (IOException e) {
            // ignore
        }
    }

    /**
     * Check if the specified file exists.
     * @param filename      The filename
     * @return              Whether the file exists or not
     */
    public static boolean fileExists(String filename) {
        if (filename == null) {
            return false;
        }
        return new File(filename).exists();
    }

    public static boolean fileWritable(String filename) {
        return fileExists(filename) && new File(filename).canWrite();
    }

    public static String readLine(String filename) {
        if (filename == null) {
            return null;
        }
        BufferedReader br = null;
        String line = null;
        try {
            br = new BufferedReader(new FileReader(filename), 1024);
            line = br.readLine();
        } catch (IOException e) {
            return null;
        } finally {
            if (br != null) {
                try {
                    br.close();
                } catch (IOException e) {
                    // ignore
                }
            }
        }
        return line;
    }

    public static List<String> readLineAsArray(String filename) {
        if (filename == null) {
            return null;
        }
        String line = readLine(filename);
        if (line == null || line.trim().isEmpty()) {
            return null;
        }
        return new ArrayList<>(Arrays.asList(line.trim().split("\\s+")));
    }

    public static boolean getFileValueAsBoolean(String filename, boolean defValue) {
        String fileValue = readLine(filename);
        if(fileValue!=null){
            return (fileValue.equals("0")?false:true);
        }
        return defValue;
    }

    public static String getFileValue(String filename, String defValue) {
        String fileValue = readLine(filename);
        if(fileValue!=null){
            return fileValue;
        }
        return defValue;
    }

    private static final String DEVFREQ_DIR = "/sys/class/devfreq";
    private static final String CPUFREQ_DIR = "/sys/devices/system/cpu/cpufreq";

    /**
     * The GPU's devfreq directory, found by name: ffe40000.gpu_mali_vulkan on
     * the A311D with the Arm kbase driver (ffe40000.gpu with panfrost)
     * (fde60000.gpu, fb000000.gpu, 27800000.gpu on the Rockchip handhelds this
     * app came from). Null if there is none.
     */
    public static String findGpuDevfreq() {
        File[] entries = new File(DEVFREQ_DIR).listFiles(
                (dir, name) -> name.endsWith(".gpu") || name.contains(".gpu_")
                        || name.equals("gpu"));
        if (entries == null || entries.length == 0) {
            return null;
        }
        Arrays.sort(entries);
        return entries[0].getPath();
    }

    /**
     * The cpufreq policy directories, one per CPU cluster, in CPU order:
     * policy0 (Cortex-A53) and policy2 (Cortex-A73) on the A311D.
     */
    public static List<String> findCpuPolicies() {
        List<String> policies = new ArrayList<>();
        File[] entries = new File(CPUFREQ_DIR).listFiles(
                (dir, name) -> name.matches("policy\\d+"));
        if (entries == null) {
            return policies;
        }
        Arrays.sort(entries, (a, b) -> Integer.compare(
                Integer.parseInt(a.getName().substring(6)),
                Integer.parseInt(b.getName().substring(6))));
        for (File f : entries) {
            policies.add(f.getPath());
        }
        return policies;
    }

    /** The CPUs a cpufreq policy covers, as "0-3" (or "4" for a single CPU). */
    public static String policyCpus(String policyDir) {
        List<String> cpus = readLineAsArray(policyDir + "/related_cpus");
        if (cpus == null || cpus.isEmpty()) {
            return "?";
        }
        String first = cpus.get(0);
        String last = cpus.get(cpus.size() - 1);
        return first.equals(last) ? first : first + "\u2013" + last;
    }
}
