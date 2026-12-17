using System;
using System.IO;
using System.Linq;
using System.Globalization;
using System.Threading;
class CheckLights {
    static void Check(bool ok){if(!ok)throw new Exception("Unexpected state");}
    static void Invalid(Action f){
        try{f();}catch(InvalidDataException){return;}
        throw new Exception("Expected rejection");
    }
    static int Main(string[] args){
        Thread.CurrentThread.CurrentCulture=CultureInfo.GetCultureInfo("ru-RU");
        string dir=Path.Combine(args[0],Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(dir);
        string src=Path.Combine(dir,"unit.grm"),file=src+".lights";
        try{
            var profile=AirProfile.Validate("surface ground/sand sand 0,75\nroom -4 0 -4 0 3 4 1\nroom 0 0 -4 5 3 4 1\ndoor 0 1 0 0 0 -1 0 2 1 0,7 2");
            Check(profile.Contains("sand 0.75")&&profile.Contains("0.7 2"));
            Invalid(()=>AirProfile.Validate(profile+"surface ground\\Sand dust 0"));
            Invalid(()=>AirProfile.Validate(profile+"door 0 1 1 0 0 -1 0 2 1 1 1"));
            Invalid(()=>AirProfile.Validate(profile+"room 0 0 0 4 4 4 1"));
            Invalid(()=>AirProfile.Validate("surface dirt dust NaN"));
            var doc=LightDocument.Read(file);
            Check(LightDocument.Parse("0,75",4,1)==.75f);
            for(int i=0;i<64;i++)doc.rows.Add(new float[]{i,-1.25f,2,.05f,1,0,.73f,4096});
            doc.Save(file);
            var data=File.ReadAllText(file);
            Check(!data.Contains(",")&&LightDocument.Read(file).rows.Count==64);
            doc.rows.Add(doc.rows[0]);Invalid(()=>doc.Save(file));doc.rows.RemoveAt(64);
            foreach(float bad in new[]{-1,1.01f,float.NaN,float.PositiveInfinity}){
                doc.rows[0][4]=bad;Invalid(()=>doc.Save(file));
            }
            Check(File.ReadAllText(file)==data);
            using(var output=new BinaryWriter(File.Create(src))){
                output.Write(0x314d5247);output.Write(1);output.Write(0);output.Write(3);output.Write(0);
                foreach(float x in new[]{-8192f,0,-8192f,-8191f,1,-8191f})output.Write(x);
                output.Write(new byte[60]);
            }
            var project=GammaProject.Create(dir,"Test");
            var target=Path.Combine(project.folder,"scenes","unit.grm");
            foreach(string invalid in new[]{"broken","0 2 0 6 1 0,75 0 2","0\u00a02 0 6 1 0.75 0 2"}){
                File.WriteAllText(file,invalid);
                Invalid(()=>project.Save("Test","",null,false,src));Check(!File.Exists(target));
            }
            var large=String.Concat(Enumerable.Repeat("#"+new String('a',510)+"\n",2048));
            File.WriteAllText(file,large);
            Invalid(()=>LightDocument.Read(file).Save(file));Check(File.ReadAllText(file)==large);
            File.WriteAllText(file,"# ceiling"+Environment.NewLine+data);
            project.Save("Test","",null,false,src);
            Check(File.ReadAllText(target+".lights")==File.ReadAllText(file));
            var edited=LightDocument.Read(target+".lights");
            edited.rows.Clear();edited.Save(target+".lights");
            Check(LightDocument.Read(target+".lights").rows.Count==0&&LightDocument.Read(file).rows.Count==64);
            File.AppendAllText(target+".lights","# changed");
            try{edited.Save(target+".lights");throw new Exception("External change lost");}catch(IOException){}
            Console.WriteLine("Editor: 64 lamps, locale, bounds, atomic save, import, rollback and external edits OK");
            return 0;
        }catch(Exception e){Console.Error.WriteLine(e);return 1;}
    }
}
