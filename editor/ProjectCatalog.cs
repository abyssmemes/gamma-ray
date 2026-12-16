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
    public string id,name,terrain;
    public bool forest=true;
    public string[] tags;
    internal string folder;
    internal string FileName {get{return Path.Combine(folder,Marker);}}
    internal string Bindings {get{return Path.Combine(folder,"extensions.json");}}
    internal string TerrainPath {get{return String.IsNullOrEmpty(terrain)?null:Path.Combine(folder,"terrain",terrain);}}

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
        p.folder=Path.GetDirectoryName(path);
        return p;
    }
    internal void Save(string title,string labels,string height,bool showForest){
        var disk=Open(FileName);
        if(id!=disk.id)throw new InvalidDataException("В папке другой проект. Откройте его заново.");
        title=title.Trim();
        if(title.Length<1||title.Length>64)throw new InvalidDataException("Имя должно содержать от 1 до 64 символов.");
        var names=labels.Split(new[]{' ',',',';','\t'},StringSplitOptions.RemoveEmptyEntries)
            .Distinct(StringComparer.OrdinalIgnoreCase).ToArray();
        if(names.Length>32||names.Any(t=>t.Length>32))throw new InvalidDataException("До 32 меток по 32 символа.");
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
            }
            height=Path.GetFileName(dest);
        }
        disk.name=title;disk.tags=names;disk.terrain=height;disk.forest=showForest;
        ProjectFiles.Write(FileName,disk,false);
        name=title;tags=names;terrain=height;forest=disk.forest;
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
