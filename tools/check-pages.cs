using System;
using System.IO;

class ReadPages {
    static int Main(string[] args){
        string label=GammaProject.DescribeScene(args[0]);
        Console.WriteLine(label);
        if(!label.Contains("промежуточных страниц 4"))return 1;
        var data=File.ReadAllBytes(args[0]);
        int group=16+36*BitConverter.ToInt32(data,4);
        // Aliasing an intermediate page to its root must fail on import.
        int root=BitConverter.ToInt32(data,group+8)&4095;
        BitConverter.GetBytes(0x80000000u|(uint)(root<<12|root)).CopyTo(data,group+8);
        var invalid=args[0]+".invalid";
        File.WriteAllBytes(invalid,data);
        try{GammaProject.DescribeScene(invalid);}
        catch(InvalidDataException){return 0;}
        return 2;
    }
}
