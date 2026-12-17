// Project discovery and filtering adapted to C# from Godot 4.5-stable,
// editor/project_manager/project_list.cpp. See third_party/godot/LICENSE.txt.
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text;
using System.Threading;
using System.Web.Script.Serialization;

internal static class ProjectFiles {
    internal static readonly JavaScriptSerializer Json=new JavaScriptSerializer();
    internal static void Write(string path,object value,bool create){
        string temp=path+"."+Guid.NewGuid().ToString("N")+".tmp";
        try{
            File.WriteAllText(temp,Json.Serialize(value)+Environment.NewLine,new UTF8Encoding(false));
            if(!create&&File.Exists(path))File.Replace(temp,path,null);
            else File.Move(temp,path);
        }finally{if(File.Exists(temp))File.Delete(temp);}
    }
    internal static T Read<T>(string path){
        if(new FileInfo(path).Length>1024*1024)throw new InvalidDataException("Слишком большой JSON проекта.");
        return Json.Deserialize<T>(File.ReadAllText(path,Encoding.UTF8));
    }
    internal static bool Same(string left,string right){
        return String.Equals(left,right,StringComparison.OrdinalIgnoreCase);
    }
}

sealed class GammaProject {
    public const string Marker="project.gamma.json";
    public int version;
    public string id,name,terrain,scene;
    public bool forest=true;
    public string[] tags;
    internal string folder;
    internal string FileName {get{return Path.Combine(folder,Marker);}}
    internal string Bindings {get{return Path.Combine(folder,"extensions.json");}}
    internal string Weather {get{return Path.Combine(folder,"environment.grw");}}
    internal string TerrainPath {get{return String.IsNullOrEmpty(terrain)?null:Path.Combine(folder,"terrain",terrain);}}
    internal string ScenePath {get{return String.IsNullOrEmpty(scene)?null:Path.Combine(folder,"scenes",scene);}}

    internal static GammaProject Create(string parent,string label){
        label=label.Trim();
        if(!Directory.Exists(parent)||label.Length==0||label.Length>64||label.EndsWith(".")||
           label.IndexOfAny(Path.GetInvalidFileNameChars())>=0)
            throw new InvalidDataException("Выберите существующую папку и короткое имя без специальных символов.");
        var dir=Path.GetFullPath(Path.Combine(parent,label));
        if(File.Exists(dir)||Directory.Exists(dir)&&Directory.EnumerateFileSystemEntries(dir).Any())
            throw new IOException("Папка проекта занята. Укажите другое имя или откройте существующий проект.");
        var p=new GammaProject{version=1,id="p_"+Guid.NewGuid().ToString("N"),name=label,folder=dir,tags=new string[0]};
        Directory.CreateDirectory(dir);
        ProjectFiles.Write(p.FileName,p,true);
        return p;
    }
    internal static GammaProject Open(string path){
        path=Path.GetFullPath(path);
        if(!ProjectFiles.Same(Path.GetFileName(path),Marker))throw new InvalidDataException("Выберите "+Marker);
        var p=ProjectFiles.Read<GammaProject>(path);
        Guid guid;
        if(p==null||p.version!=1||p.id==null||!p.id.StartsWith("p_",StringComparison.Ordinal)||
            !Guid.TryParseExact(p.id.Substring(2),"N",out guid)||String.IsNullOrWhiteSpace(p.name)||p.name.Length>64||
            p.tags==null||p.tags.Any(String.IsNullOrWhiteSpace))
            throw new InvalidDataException("Неподдерживаемый формат проекта.");
        if(!String.IsNullOrEmpty(p.terrain)&&(p.terrain.IndexOfAny(Path.GetInvalidFileNameChars())>=0||
            !p.terrain.EndsWith(".grh",StringComparison.OrdinalIgnoreCase)))
            throw new InvalidDataException("Некорректное имя ландшафта.");
        if(!String.IsNullOrEmpty(p.scene)&&(p.scene.IndexOfAny(Path.GetInvalidFileNameChars())>=0||
            !p.scene.EndsWith(".grm",StringComparison.OrdinalIgnoreCase)))
            throw new InvalidDataException("Некорректное имя сцены.");
        p.folder=Path.GetDirectoryName(path);
        return p;
    }
    static void CheckBounds(BinaryReader r){
        float x=r.ReadSingle(),y=r.ReadSingle(),z=r.ReadSingle();
        float a=r.ReadSingle(),b=r.ReadSingle(),c=r.ReadSingle();
        if(!(x>=-10000&&x<=a&&a<=10000&&y>=-10000&&y<=b&&b<=10000&&z>=-10000&&z<=c&&c<=10000))
            throw new InvalidDataException("Некорректные границы GRM3.");
    }
    static long ReadGroups(BinaryReader r,int meshes,out string label){
        int groups=r.ReadInt32(),placements=r.ReadInt32();
        if(groups<1||groups>4096||placements<groups||placements>65536)
            throw new InvalidDataException("Некорректное число экземпляров или участков.");
        long bytes=16+36L*(groups+meshes)+24L*placements;
        int runs=0,remaining=placements,proxies=0,intermediate=0;
        long previous=-1;
        bool paged=false;
        var pageSize=new int[meshes];
        var pages=new HashSet<int>();
        var sources=new HashSet<int>();
        var detailLevels=new HashSet<int>();
        for(int i=0;i<meshes;i++){
            int key=r.ReadInt32(),vertices=r.ReadInt32(),batches=r.ReadInt32();
            int detail=batches>>16;
            batches&=65535;
            if(detail!=0&&(detail<4||detail>1022||detail%4==3||!detailLevels.Add(detail)))
                throw new InvalidDataException("Проверьте семейство и уровень детализации GRM3.");
            runs+=batches;
            if(key!=i||vertices<3||vertices>196608||vertices%3!=0||batches<1||batches>4096||
                batches>vertices/3||runs>65536)throw new InvalidDataException("Повреждён каталог моделей GRM3.");
            pageSize[i]=detail==0&&vertices<=1536?vertices:0;
            CheckBounds(r);bytes+=32L*vertices;
        }
        for(int i=0;i<groups;i++){
            uint key=r.ReadUInt32();
            int n=r.ReadInt32(),far=r.ReadInt32(),middle=-1;
            if(i==0)paged=(key&0x80000000u)!=0;
            if(paged&&((uint)far&0xff000000u)==0x80000000u){
                middle=(far>>12)&4095;far&=4095;intermediate++;
            }
            if(key<=previous||(paged?((key&0xff000000u)!=0x80000000u||n!=1):key>=4096)||
                n<1||n>remaining||far< -1||far>=meshes||middle>=meshes)
                throw new InvalidDataException("Повреждён участок GRM3.");
            CheckBounds(r);
            previous=key;remaining-=n;
            if(far>=0)proxies++;
            for(int j=0;j<n;j++){
                int model=r.ReadInt32();
                float x=r.ReadSingle(),y=r.ReadSingle(),z=r.ReadSingle(),a=r.ReadSingle(),b=r.ReadSingle();
                double scale=Math.Sqrt(a*a+b*b);
                if(model<0||model>=meshes||!(Math.Abs(x)<=8192&&Math.Abs(y)<=10000&&Math.Abs(z)<=8192&&
                    scale>=.00009&&scale<=1000.01))throw new InvalidDataException("Проверьте размещение объекта GRM3.");
                if(paged){
                    foreach(int id in new[]{model,far,middle})
                        if(id>=0&&(pageSize[id]==0||!pages.Add(id)))
                            throw new InvalidDataException("Некорректная страница геометрии.");
                    if(middle>=0&&!(pageSize[far]<pageSize[middle]&&pageSize[middle]<pageSize[model]))
                        throw new InvalidDataException("Некорректные уровни геометрии.");
                }
                sources.Add(model);
            }
        }
        if(remaining!=0||(paged&&pages.Count!=meshes))throw new InvalidDataException("Число объектов GRM3 не совпадает с каталогом.");
        label="   ·   моделей "+sources.Count+"   ·   объектов "+placements+"   ·   HLOD "+proxies+"/"+groups;
        if(paged)label+="   ·   промежуточных страниц "+intermediate;
        return bytes;
    }
    static string DescribeProbes(string path,BinaryReader scene){
        if(!File.Exists(path+".gri"))return "";
        using(var r=new BinaryReader(File.OpenRead(path+".gri"))){
            uint version=r.ReadUInt32();
            if(version!=0x31495247&&version!=0x32495247)throw new InvalidDataException("Нужен файл световых проб GRI1 или GRI2.");
            long brick=version==0x31495247?24576L:28672L;
            uint expected=r.ReadUInt32();
            for(int i=0;i<3;i++){
                int v=r.ReadInt32();
                if(v< -1250||v>1250)throw new InvalidDataException("Проверьте начало области световых проб.");
            }
            int count=1;
            for(int i=0;i<3;i++){
                int v=r.ReadInt32();
                if(v<1||v>64)throw new InvalidDataException("Проверьте размер области световых проб.");
                count*=v;
            }
            if(count>512||r.BaseStream.Length!=32L+brick*count)
                throw new InvalidDataException("Повреждён файл световых проб.");
            int length=(int)scene.BaseStream.Position;
            scene.BaseStream.Position=0;
            uint hash=2166136261u;
            foreach(byte b in scene.ReadBytes(length))hash=unchecked((hash^b)*16777619u);
            if(hash!=expected)throw new InvalidDataException("Изменилось размещение объектов. Пересоберите световые пробы.");
            return "   ·   блоков света "+count;
        }
    }
    internal static string DescribeScene(string path){
        if(!path.EndsWith(".grm",StringComparison.OrdinalIgnoreCase))throw new InvalidDataException("Нужна сцена GRM.");
        using(var r=new BinaryReader(File.OpenRead(path))){
            uint magic=r.ReadUInt32();
            bool shared=magic==0x334d5247,mapped=magic==0x324d5247||shared;
            if(!mapped&&magic!=0x314d5247)throw new InvalidDataException("Нужна сцена GRM1, GRM2 или GRM3.");
            int count=r.ReadInt32(),previous=-1;
            if(count<1||count>4096)throw new InvalidDataException("Некорректное число участков.");
            long size=8+36*count,triangles=0;
            string label="";
            if(shared){
                size=ReadGroups(r,count,out label);
                label+=DescribeProbes(path,r);
            }
            else for(int i=0;i<count;++i){
                int key=r.ReadInt32(),near=r.ReadInt32(),far=r.ReadInt32();
                if(key<=previous||key>=4096||near<3||near>196608||near%3!=0||far<0||far>=near||far%3!=0)
                    throw new InvalidDataException("Повреждён каталог GRM.");
                previous=key;
                size+=(mapped?32L:20L)*(near+far);triangles+=near/3;
                float x=key%64*256-8192,z=key/64*256-8192;
                float a=r.ReadSingle(),b=r.ReadSingle(),c=r.ReadSingle();
                float d=r.ReadSingle(),e=r.ReadSingle(),f=r.ReadSingle();
                if(!(a>=x-256&&a<=d&&d<=x+512&&b>=-10000&&b<=e&&e<=10000&&c>=z-256&&c<=f&&f<=z+512))
                    throw new InvalidDataException("Некорректные границы GRM.");
            }
            string info="";
            if(mapped){
                r.BaseStream.Position=size;
                int materials=r.ReadInt32();
                if(materials<1||materials>4096)throw new InvalidDataException("Некорректное число материалов GRM2.");
                size+=4;
                long bytes=0;
                for(int i=0;i<materials;++i){
                    r.BaseStream.Position=size;
                    int w=r.ReadInt32(),h=r.ReadInt32(),flags=r.ReadInt32();
                    if(flags<0||flags>=2048||((flags&1024)!=0&&(flags&(128|256))!=128)||
                        ((flags&(128|256|512))!=0&&(flags&1)==0)||((flags&64)!=0&&((flags&1)==0||(flags&16)!=0))||(flags==0?w!=0||h!=0:
                        w<1||h<1||w>2048||h>2048||(w&(w-1))!=0||(h&(h-1))!=0))
                        throw new InvalidDataException("Проверьте размеры текстур GRM2.");
                    for(int k=0;k<5;k++){
                        float value=r.ReadSingle();
                        if(!(value>=0&&value<=(k<2?1:64)))throw new InvalidDataException("Некорректный материал GRM2.");
                    }
                    size+=32;
                    while(w>0){
                        long level=w*h*((flags&32)!=0?12L:8L);
                        size+=level;bytes+=level;
                        if(w==1&&h==1)break;
                        w=Math.Max(1,w/2);h=Math.Max(1,h/2);
                    }
                }
                info="   ·   материалов "+materials+"   ·   карты "+(bytes/1048576.0).ToString("0.##")+" МиБ";
            }
            if(size!=r.BaseStream.Length)throw new InvalidDataException("Некорректная длина GRM.");
            if(!shared)label="   ·   участков "+count+"   ·   треугольников "+triangles;
            return Path.GetFileName(path)+label+info;
        }
    }
    internal void Save(string title,string labels,string height,bool showForest,string objects){
        var disk=Open(FileName);
        if(id!=disk.id)throw new InvalidDataException("В папке другой проект. Откройте его заново.");
        title=title.Trim();
        if(title.Length<1||title.Length>64)throw new InvalidDataException("Имя должно содержать от 1 до 64 символов.");
        var names=labels.Split(new[]{' ',',',';','\t'},StringSplitOptions.RemoveEmptyEntries)
            .Distinct(StringComparer.OrdinalIgnoreCase).ToArray();
        if(names.Length>32||names.Any(t=>t.Length>32))throw new InvalidDataException("До 32 меток по 32 символа.");
        string modelPath=null,modelTarget=null;
        if(!String.IsNullOrEmpty(objects)){
            modelPath=Path.GetFullPath(objects);
            DescribeScene(modelPath);
            modelTarget=Path.Combine(folder,"scenes",Path.GetFileName(modelPath));
            if(!ProjectFiles.Same(modelPath,modelTarget)&&File.Exists(modelTarget))
                throw new IOException("Сцена с таким именем уже есть в проекте. Выберите её или переименуйте исходный файл.");
        }
        string copiedHeight=null,copiedScene=null,copiedProbes=null,copiedLights=null;
        try{
            if(!String.IsNullOrEmpty(height)){
                var src=Path.GetFullPath(height);
                if(!File.Exists(src)||!src.EndsWith(".grh",StringComparison.OrdinalIgnoreCase))
                    throw new FileNotFoundException("Карта высот GRH не найдена.",src);
                using(var r=new BinaryReader(File.OpenRead(src))){
                    if(r.ReadUInt32()!=0x31485247)throw new InvalidDataException("Нужна карта GRH1.");
                    uint width=r.ReadUInt32(),n=(width-1)/32;
                    float scale=r.ReadSingle(),low=r.ReadSingle();
                    if(n<1||n>256||n*32+1!=width||(n&(n-1))!=0||
                        !(scale>0&&low>=-10000&&low+65535.0*scale<=10000.01)||
                        r.BaseStream.Length!=16+((4*n*n-1)/3)*37*37*2)
                        throw new InvalidDataException("Повреждена карта GRH1.");
                }
                var dir=Path.Combine(folder,"terrain");
                Directory.CreateDirectory(dir);
                string dest=Path.Combine(dir,Path.GetFileName(src));
                if(!ProjectFiles.Same(src,dest)){
                    if(File.Exists(dest))throw new IOException("Карта с таким именем уже есть в проекте. Выберите её или переименуйте исходный файл.");
                    File.Copy(src,dest,false);
                    copiedHeight=dest;
                }
                height=Path.GetFileName(dest);
            }
            if(modelPath!=null&&!ProjectFiles.Same(modelPath,modelTarget)){
                Directory.CreateDirectory(Path.GetDirectoryName(modelTarget));
                File.Copy(modelPath,modelTarget,false);
                copiedScene=modelTarget;
                if(File.Exists(modelTarget+".lights"))throw new IOException("В проекте уже есть источники с таким именем.");
                if(File.Exists(modelPath+".lights")){
                    LightDocument.Read(modelPath+".lights");
                    File.Copy(modelPath+".lights",modelTarget+".lights",false);
                    copiedLights=modelTarget+".lights";
                }
                if(File.Exists(modelTarget+".gri"))throw new IOException("В проекте уже есть файл проб с таким именем.");
                if(File.Exists(modelPath+".gri")){
                    File.Copy(modelPath+".gri",modelTarget+".gri",false);
                    copiedProbes=modelTarget+".gri";
                }
            }
            disk.name=title;disk.tags=names;disk.terrain=height;disk.forest=showForest;disk.scene=Path.GetFileName(modelTarget);
            ProjectFiles.Write(FileName,disk,false);
        }catch{
            if(copiedHeight!=null)File.Delete(copiedHeight);
            if(copiedLights!=null)File.Delete(copiedLights);
            if(copiedProbes!=null)File.Delete(copiedProbes);
            if(copiedScene!=null)File.Delete(copiedScene);
            throw;
        }
        name=title;tags=names;terrain=height;forest=disk.forest;scene=disk.scene;
    }
}

sealed class ProjectCatalog {
    public class Entry {
        public string path;
        public bool favorite;
        public long opened;
        internal GammaProject project;
        internal string issue;
        internal void Reload(){
            try{project=GammaProject.Open(path);issue=null;}
            catch(Exception e){project=null;issue=e.Message;}
        }
        internal string Name {get{return project!=null?project.name:Path.GetFileName(Path.GetDirectoryName(path));}}
        internal bool Matches(string query){
            // As in Godot, tag filters intersect. Only an explicit path
            // separator extends a folder-name query to all its parents.
            var search=new List<string>();
            foreach(var term in query.Split(new[]{' ','\t'},StringSplitOptions.RemoveEmptyEntries)){
                if(term.StartsWith("tag:",StringComparison.OrdinalIgnoreCase)){
                    if(project==null||!project.tags.Contains(term.Substring(4),StringComparer.OrdinalIgnoreCase))return false;
                }else search.Add(term);
            }
            var text=String.Join(" ",search).Replace('/','\\');
            var dir=Path.GetDirectoryName(path);
            if(!text.Contains("\\"))dir=Path.GetFileName(dir);
            return Name.IndexOf(text,StringComparison.OrdinalIgnoreCase)>=0||
                dir.IndexOf(text,StringComparison.OrdinalIgnoreCase)>=0;
        }
    }
    internal readonly List<Entry> items;
    readonly string file;
    internal ProjectCatalog(string directory){
        Directory.CreateDirectory(directory);
        file=Path.Combine(directory,"projects.json");
        items=File.Exists(file)?ProjectFiles.Read<List<Entry>>(file):new List<Entry>();
        if(items==null||items.Any(e=>e==null||String.IsNullOrWhiteSpace(e.path)))
            throw new InvalidDataException("Неверный каталог проектов.");
        foreach(var entry in items)entry.Reload();
    }
    internal void Save(){ProjectFiles.Write(file,items,false);}
    internal Entry Register(string path,bool touch){
        path=Path.GetFullPath(path);
        var item=items.Find(e=>ProjectFiles.Same(path,e.path));
        if(item==null){item=new Entry{path=path};items.Add(item);}
        item.Reload();
        if(touch&&item.project!=null)item.opened=DateTime.UtcNow.Ticks;
        return item;
    }
    internal IEnumerable<Entry> Filter(string query){
        return items.Where(e=>e.Matches(query)).OrderByDescending(e=>e.favorite)
          .ThenByDescending(e=>e.opened).ThenBy(e=>e.Name,StringComparer.OrdinalIgnoreCase)
          .ThenBy(e=>e.path,StringComparer.OrdinalIgnoreCase);
    }
    internal static List<string> Scan(string root,CancellationToken token){
        var found=new List<string>();
        var folders=new Stack<string>();
        folders.Push(Path.GetFullPath(root));
        while(folders.Count!=0){
            token.ThrowIfCancellationRequested();
            var dir=folders.Pop();
            var file=Path.Combine(dir,GammaProject.Marker);
            if(File.Exists(file))found.Add(file);
            try{
                foreach(var sub in new DirectoryInfo(dir).EnumerateDirectories()){
                    token.ThrowIfCancellationRequested();
                    if(sub.Name.StartsWith(".")||(sub.Attributes&FileAttributes.ReparsePoint)!=0)continue;
                    folders.Push(sub.FullName);
                }
            }catch(UnauthorizedAccessException){}catch(IOException){}
        }
        return found;
    }
}
