using System;
using System.Diagnostics;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.IO;
using System.Linq;
using System.Threading;
using System.Threading.Tasks;
using System.Windows.Forms;

static class Studio {
    internal static readonly Color Ink=Color.FromArgb(20,36,41),Panel=Color.FromArgb(32,51,57),
        Paper=Color.FromArgb(233,240,237),Mint=Color.FromArgb(139,225,195),
        Faint=Color.FromArgb(173,194,193),Orange=Color.FromArgb(255,158,75);
    internal static void Setup(Form f,string title,int w,int h){
        f.Text="Gamma-Ray   /   "+title;f.AutoScaleMode=AutoScaleMode.None;
        f.Font=new Font("Segoe UI",10);f.BackColor=Ink;f.ForeColor=Paper;
        f.FormBorderStyle=FormBorderStyle.FixedSingle;f.MaximizeBox=false;
        f.ClientSize=new Size(w,h);f.StartPosition=FormStartPosition.CenterParent;
        f.KeyPreview=true;
    }
    internal static Label Text(Control root,string text,int x,int y,int w,int h,float size,Color fg,bool bold=false){
        var label=new Label{Text=text,Font=new Font("Segoe UI",size,bold?FontStyle.Bold:FontStyle.Regular),
            ForeColor=fg,AutoEllipsis=true,UseMnemonic=false,TextAlign=ContentAlignment.MiddleLeft};
        label.SetBounds(x,y,w,h);root.Controls.Add(label);return label;
    }
    internal static Button Action(Control root,string caption,int x,int y,int w,Action click,bool primary=false){
        var button=new Button{Text=caption,FlatStyle=FlatStyle.Flat,Cursor=Cursors.Hand,
            BackColor=primary?Mint:Color.FromArgb(49,72,78),ForeColor=primary?Ink:Paper,
            Font=new Font("Segoe UI",10,FontStyle.Bold),UseMnemonic=false};
        button.FlatAppearance.BorderSize=0;button.SetBounds(x,y,w,39);
        button.Click+=(s,e)=>Guard(root,click);root.Controls.Add(button);
        return button;
    }
    internal static void Guard(Control root,Action fn){
        try{fn();}catch(Exception e){MessageBox.Show(root,e.Message,"Gamma-Ray",MessageBoxButtons.OK,MessageBoxIcon.Warning);}
    }
    internal static TextBox Field(Control root,string value,int x,int y,int w){
        var bg=new Panel{BackColor=Paper};
        bg.SetBounds(x,y,w,38);root.Controls.Add(bg);
        var box=new TextBox{Text=value,BorderStyle=BorderStyle.None,BackColor=Paper,ForeColor=Ink,
            Font=new Font("Segoe UI",11)};
        box.SetBounds(10,8,w-20,24);bg.Controls.Add(box);return box;
    }
    internal static string PickFolder(IWin32Window parent,string hint,string start){
        using(var d=new FolderBrowserDialog{Description=hint,SelectedPath=start})
            return d.ShowDialog(parent)==DialogResult.OK?d.SelectedPath:null;
    }
}

sealed class NewProject : Form {
    internal GammaProject created;
    internal NewProject(){
        Studio.Setup(this,"Новый проект",560,314);
        Studio.Text(this,"Новый проект",24,16,470,36,17,Studio.Paper,true);
        Studio.Text(this,"Имя проекта и новой папки",24,66,500,23,10,Studio.Faint);
        var name=Studio.Field(this,"",24,94,512);
        Studio.Text(this,"Родительская папка",24,148,450,24,10,Studio.Faint);
        var folder=Studio.Field(this,Environment.GetFolderPath(Environment.SpecialFolder.MyDocuments),24,177,408);
        Studio.Action(this,"Обзор…",442,177,94,()=>{
            var path=Studio.PickFolder(this,"Расположение нового проекта",folder.Text);
            if(path!=null)folder.Text=path;
        });
        CancelButton=Studio.Action(this,"Отмена",264,251,118,Close);
        AcceptButton=Studio.Action(this,"Создать",392,251,144,()=>{
            created=GammaProject.Create(folder.Text.Trim(),name.Text);
            DialogResult=DialogResult.OK;
        },true);
        Shown+=(s,e)=>name.Focus();
    }
}

class StudioWindow : Form {
    protected override bool ShowWithoutActivation {get{return !ShowInTaskbar;}}
}

sealed class Inspector : StudioWindow {
    readonly GammaProject data;
    readonly string root;
    readonly TextBox title,tags;
    readonly Label terrain,status,scene;
    readonly CheckBox forest;
    readonly Button save,run;
    string height,objects;
    bool dirty,busy;
    internal Inspector(string rootPath,GammaProject item){
        root=rootPath;data=item;
        Studio.Setup(this,"Свойства проекта",760,594);
        Studio.Text(this,"Проект",28,16,650,45,21,Studio.Paper,true);
        Studio.Text(this,data.folder,30,60,696,27,10,Studio.Faint);
        Studio.Text(this,"Название",30,100,344,24,10,Studio.Faint);
        Studio.Text(this,"Метки через запятую",385,100,345,24,10,Studio.Faint);
        title=Studio.Field(this,data.name,30,129,342);tags=Studio.Field(this,String.Join(", ",data.tags),385,129,345);
        title.TextChanged+=(s,e)=>dirty=true;tags.TextChanged+=(s,e)=>dirty=true;
        Studio.Text(this,"Стартовая сцена   /   Horizon",30,190,640,29,12,Studio.Mint,true);
        terrain=Studio.Text(this,"",30,223,699,32,10,Studio.Paper);
        scene=Studio.Text(this,"",30,318,699,32,10,Studio.Paper);
        objects=data.ScenePath;
        height=data.TerrainPath;
        UpdateLabel();
        Studio.Action(this,"Выбрать GRH…",30,263,169,()=>{
            using(var d=new OpenFileDialog{Filter="Ландшафт Gamma-Ray (*.grh)|*.grh",Title="Скопировать карту в проект при сохранении"}){
                if(d.ShowDialog(this)!=DialogResult.OK)return;
                height=d.FileName;dirty=true;UpdateLabel();
            }
        });
        Studio.Action(this,"Встроенный рельеф",210,263,191,()=>{height=null;dirty=true;UpdateLabel();});
        forest=new CheckBox{Text="Растительность и тени",Checked=data.forest,ForeColor=Studio.Mint};
        forest.SetBounds(430,263,298,39);
        forest.CheckedChanged+=(s,e)=>dirty=true;
        Controls.Add(forest);
        Studio.Action(this,"Выбрать GRM…",30,358,169,()=>{
            using(var d=new OpenFileDialog{Filter="Объекты Gamma-Ray (*.grm)|*.grm",Title="Добавить статические объекты"}){
                if(d.ShowDialog(this)!=DialogResult.OK)return;
                scene.Text=GammaProject.DescribeScene(d.FileName);
                objects=d.FileName;dirty=true;
            }
        });
        Studio.Action(this,"Без объектов",210,358,191,()=>{objects=null;dirty=true;UpdateLabel();});
        Studio.Action(this,"Источники",412,358,140,()=>{
            if(objects==null)throw new InvalidOperationException("Выберите файл GRM для привязки источников.");
            if(!ProjectFiles.Same(data.ScenePath,objects))
                throw new InvalidOperationException("Сохраните проект с выбранным GRM, чтобы редактировать его копию.");
            using(var form=new ClusterLights(objects+".lights"))form.ShowDialog(this);
        });
        Studio.Action(this,"Свет и погода…",563,358,165,()=>{
            using(var form=new Atmosphere(data.Weather)){
                if(form.ShowDialog(this)==DialogResult.OK)Save(true);
            }
        });
        Studio.Text(this,"При сохранении редактор копирует внешние файлы в проект и сохраняет оригиналы.",30,402,694,24,9,Studio.Faint);
        Studio.Action(this,"Расширения мода",30,455,192,()=>{
            using(var form=new Extensions(data.Bindings,data.id))form.ShowDialog(this);
        });
        Studio.Action(this,"Воздух R4",230,455,130,()=>{
            using(var form=new AirProfile(data.folder))form.ShowDialog(this);
        });
        save=Studio.Action(this,"Сохранить",368,455,140,()=>Save(false));
        run=Studio.Action(this,"▶   Запустить    F5",518,455,212,()=>Save(true),true);
        status=Studio.Text(this,"В Horizon нажмите M для просмотра каналов материалов и детализации текстур.",30,516,695,49,10,Studio.Faint);
        KeyDown+=(s,e)=>{
            if(e.KeyCode==Keys.F5)run.PerformClick();
            if(e.Control&&e.KeyCode==Keys.S){e.SuppressKeyPress=true;save.PerformClick();}
        };
        FormClosing+=(s,e)=>{
            if(busy){e.Cancel=true;return;}
            if(dirty&&MessageBox.Show(this,"Закрыть без сохранения?","Проект",
                MessageBoxButtons.YesNo,MessageBoxIcon.Question)!=DialogResult.Yes)e.Cancel=true;
        };
    }
    void UpdateLabel(){
        scene.Text="Статические объекты   ·   нет файла GRM";
        if(objects!=null){
            try{scene.Text=GammaProject.DescribeScene(objects);}
            catch(Exception e){scene.Text="Проверьте файл GRM   ·   "+e.Message;}
        }
        if(height==null){terrain.Text="Процедурная долина   ·   16,384 × 16,384 км";return;}
        terrain.Text=ProjectFiles.Same(height,data.TerrainPath)?
            Path.Combine("terrain",Path.GetFileName(height)):Path.GetFileName(height)+"   ·   будет скопирована";
    }
    internal static ProcessStartInfo Preview(string root,GammaProject item){
        string exe=Path.Combine(root,@".build\axr\OutputDirectory\Binaries\Release\AdvancedXRay.exe");
        if(!File.Exists(exe))throw new FileNotFoundException("Сначала соберите движок через tools/build.ps1.");
        string args=item.forest?"-gamma_horizon":"-gamma_horizon_bare";
        if(item.TerrainPath!=null){
            if(!File.Exists(item.TerrainPath))throw new FileNotFoundException("Файл рельефа отсутствует.",item.TerrainPath);
            args+=" \""+item.TerrainPath+"\"";
        }
        if(item.ScenePath!=null){
            GammaProject.DescribeScene(item.ScenePath);
            args+=" \""+item.ScenePath+"\"";
        }
        if(File.Exists(item.Weather)){
            Atmosphere.LoadProfile(item.Weather);
            args+=" \""+item.Weather+"\"";
        }
        return new ProcessStartInfo(exe,args){WorkingDirectory=Path.GetDirectoryName(exe),UseShellExecute=false};
    }
    async void Save(bool launch){
        if(busy)return;
        try{
            if(dirty){
                busy=true;Enabled=false;status.Text="Сохранение проекта…";
                string name=title.Text,labels=tags.Text,file=height;
                bool showForest=forest.Checked;
                string sceneFile=objects;
                await Task.Run(()=>data.Save(name,labels,file,showForest,sceneFile));
                height=data.TerrainPath;objects=data.ScenePath;UpdateLabel();dirty=false;
            }
            status.Text="Проект сохранён.";
            if(launch){
                using(var p=Process.Start(Preview(root,data)))status.Text="Открыт Horizon. Для выхода нажмите Esc в окне движка.";
            }
        }catch(Exception e){status.Text=e.Message;}
        finally{busy=false;Enabled=true;}
    }
}

sealed class ProjectManager : StudioWindow {
    readonly ProjectCatalog catalog;
    readonly string root;
    readonly TextBox search;
    readonly ListBox list=new ListBox();
    readonly Label status,count,empty,chosen,detail;
    readonly Button open,star,forget,scan;
    readonly Font itemTitle=new Font("Segoe UI",12,FontStyle.Bold);
    readonly Font itemPath=new Font("Segoe UI",9);
    readonly Font symbol=new Font("Segoe UI Symbol",16);
    CancellationTokenSource scanning;
    ProjectCatalog.Entry Selected {get{return list.SelectedItem as ProjectCatalog.Entry;}}
    internal ProjectManager(string rootPath,string library){
        root=rootPath;
        catalog=new ProjectCatalog(library);
        Studio.Setup(this,"Проекты",992,614);
        StartPosition=FormStartPosition.CenterScreen;DoubleBuffered=true;
        Icon=new Icon(Path.Combine(root,@"branding\gamma-ray.ico"));
        var logo=new PictureBox{Image=Icon.ToBitmap(),SizeMode=PictureBoxSizeMode.Zoom};
        logo.SetBounds(26,18,44,44);Controls.Add(logo);
        Studio.Text(this,"Gamma-Ray",82,15,215,48,20,Studio.Paper,true);
        Studio.Text(this,"МЕНЕДЖЕР ПРОЕКТОВ",300,19,270,40,10,Studio.Faint,true);
        Studio.Action(this,"+   Создать проект",764,20,201,New,true);
        Studio.Text(this,"Проекты",27,88,160,36,16,Studio.Paper,true);
        count=Studio.Text(this,"",178,89,100,35,11,Studio.Mint,true);
        Studio.Text(this,"Поиск",291,90,73,34,10,Studio.Faint);
        search=Studio.Field(this,"",365,88,337);
        search.TextChanged+=(s,e)=>RefreshList(null);
        list.DrawMode=DrawMode.OwnerDrawFixed;list.ItemHeight=78;
        list.BackColor=Studio.Panel;list.ForeColor=Studio.Paper;list.BorderStyle=BorderStyle.None;
        list.IntegralHeight=false;list.SetBounds(28,144,674,390);
        list.DrawItem+=DrawRow;list.SelectedIndexChanged+=(s,e)=>Selection();
        list.DoubleClick+=(s,e)=>Studio.Guard(this,Edit);Controls.Add(list);
        empty=Studio.Text(this,"",60,247,610,140,13,Studio.Faint);
        empty.BackColor=Studio.Panel;empty.TextAlign=ContentAlignment.MiddleCenter;empty.BringToFront();
        var panel=new Panel{BackColor=Studio.Panel};panel.SetBounds(721,144,244,390);Controls.Add(panel);
        Studio.Text(panel,"ВЫБРАННЫЙ ПРОЕКТ",16,14,215,24,9,Studio.Mint,true);
        chosen=Studio.Text(panel,"",15,44,212,34,13,Studio.Paper,true);
        detail=Studio.Text(panel,"",16,80,212,46,9,Studio.Faint);
        open=Studio.Action(panel,"Открыть",16,132,212,Edit,true);
        star=Studio.Action(panel,"В избранное",16,181,212,Favorite);
        forget=Studio.Action(panel,"Убрать из списка",16,230,212,Forget);
        Studio.Action(panel,"Добавить файл…",16,289,212,Import);
        scan=Studio.Action(panel,"Сканировать папку…",16,338,212,Scan);
        status=Studio.Text(this,"Поиск по имени, папке или метке    ·    tag:demo",27,551,935,39,10,Studio.Faint);
        KeyDown+=(s,e)=>{
            if(e.KeyCode==Keys.Enter){e.SuppressKeyPress=true;open.PerformClick();}
            if(e.Control&&e.KeyCode==Keys.F){e.SuppressKeyPress=true;search.Focus();search.SelectAll();}
        };
        FormClosing+=(s,e)=>{if(scanning!=null)scanning.Cancel();};
        RefreshList(null);
    }
    void DrawRow(object sender,DrawItemEventArgs e){
        if(e.Index<0)return;
        var item=(ProjectCatalog.Entry)list.Items[e.Index];
        var b=e.Bounds;bool active=(e.State&DrawItemState.Selected)!=0;
        using(var bg=new SolidBrush(active?Color.FromArgb(48,79,82):Studio.Panel))e.Graphics.FillRectangle(bg,b);
        if(active)using(var pen=new SolidBrush(Studio.Mint))e.Graphics.FillRectangle(pen,b.X,b.Y,4,b.Height);
        var flags=TextFormatFlags.SingleLine|TextFormatFlags.NoPrefix|TextFormatFlags.EndEllipsis;
        TextRenderer.DrawText(e.Graphics,item.favorite?"★":"◇",symbol,new Rectangle(12,b.Y+20,40,39),
            item.favorite?Studio.Orange:Studio.Faint,flags);
        TextRenderer.DrawText(e.Graphics,item.Name,itemTitle,new Rectangle(58,b.Y+11,b.Width-82,30),Studio.Paper,flags);
        TextRenderer.DrawText(e.Graphics,Path.GetDirectoryName(item.path),itemPath,new Rectangle(59,b.Y+42,b.Width-82,26),
            item.issue==null?Studio.Faint:Studio.Orange,TextFormatFlags.PathEllipsis|TextFormatFlags.SingleLine|TextFormatFlags.NoPrefix);
        using(var line=new Pen(Studio.Ink))e.Graphics.DrawLine(line,0,b.Bottom-1,b.Right,b.Bottom-1);
    }
    void Selection(){
        var item=Selected;
        open.Enabled=item!=null&&item.issue==null;forget.Enabled=star.Enabled=item!=null;
        star.Text=item!=null&&item.favorite?"Снять звезду":"В избранное";
        chosen.Text=item==null?"Нет выбора":item.Name;
        detail.Text=item==null?"Создайте проект или добавьте существующий.":item.issue??
            (item.project.tags.Length==0?"Horizon   ·   DX11":String.Join("   ·   ",item.project.tags));
    }
    void RefreshList(ProjectCatalog.Entry wanted){
        list.BeginUpdate();
        list.Items.Clear();
        foreach(var item in catalog.Filter(search.Text))list.Items.Add(item);
        if(list.Items.Count>0)list.SelectedIndex=wanted!=null&&list.Items.Contains(wanted)?list.Items.IndexOf(wanted):0;
        list.EndUpdate();
        count.Text=list.Items.Count+" / "+catalog.items.Count;
        empty.Visible=list.Items.Count==0;
        empty.Text=catalog.items.Count==0?"Начните с нового проекта\r\nили найдите project.gamma.json на диске.":"Совпадений нет";
        Selection();
    }
    void Register(string file){
        var project=GammaProject.Open(file);
        var row=catalog.Register(project.FileName,true);
        catalog.Save();search.Clear();RefreshList(row);
    }
    void New(){
        using(var dialog=new NewProject()){
            if(dialog.ShowDialog(this)!=DialogResult.OK)return;
            Register(dialog.created.FileName);Edit();
        }
    }
    void Edit(){
        var item=Selected;
        if(item==null)return;
        item.Reload();
        if(item.issue!=null){Selection();status.Text=item.issue;return;}
        item.opened=DateTime.UtcNow.Ticks;catalog.Save();
        using(var form=new Inspector(root,item.project))form.ShowDialog(this);
        item.Reload();RefreshList(item);
    }
    void Import(){
        using(var d=new OpenFileDialog{Filter="Проект Gamma-Ray|project.gamma.json"}){
            if(d.ShowDialog(this)==DialogResult.OK)Register(d.FileName);
        }
    }
    void Favorite(){
        var item=Selected;if(item==null)return;
        item.favorite=!item.favorite;catalog.Save();RefreshList(item);
    }
    void Forget(){
        var item=Selected;
        if(item==null)return;
        catalog.items.Remove(item);catalog.Save();RefreshList(null);
        status.Text="Проект убран из списка. Все файлы остались на диске.";
    }
    async void Scan(){
        if(scanning!=null){scanning.Cancel();return;}
        var dir=Studio.PickFolder(this,"Найти проекты Gamma-Ray","");if(dir==null)return;
        scanning=new CancellationTokenSource();
        var token=scanning.Token;
        scan.Text="Отменить поиск";status.Text="Поиск проектов…";
        try{
            var paths=await Task.Run(()=>ProjectCatalog.Scan(dir,token),token);
            if(IsDisposed||token.IsCancellationRequested)return;
            foreach(var path in paths)catalog.Register(path,false);
            catalog.Save();search.Clear();RefreshList(null);
            status.Text="Найдено проектов в папке — "+paths.Count;
        }catch(OperationCanceledException){if(!IsDisposed)status.Text="Поиск отменён.";}
        catch(Exception e){if(!IsDisposed)status.Text=e.Message;}
        finally{
            if(!IsDisposed)scan.Text="Сканировать папку…";
            scanning.Dispose();scanning=null;
        }
    }

    static void Check(bool condition,string detail){
        if(!condition)throw new Exception(detail);
    }
    static void Snapshot(Form form,string file){
        form.ShowInTaskbar=false;
        form.Opacity=0;
        form.Show();
        form.PerformLayout();
        using(var image=new Bitmap(form.Width,form.Height)){
            form.DrawToBitmap(image,new Rectangle(0,0,image.Width,image.Height));
            image.Save(file,System.Drawing.Imaging.ImageFormat.Png);
        }
        form.Hide();
    }
    static void Verify(string root,string output){
        string dir=Path.Combine(output,"session-"+Guid.NewGuid().ToString("N"));
        string library=Path.Combine(dir,".catalog");
        var catalog=new ProjectCatalog(library);
        var a=GammaProject.Create(dir,"Северная долина");
        var b=GammaProject.Create(dir,"Foothills");
        GammaProject.Create(library,"Ignored");
        try{GammaProject.Create(dir,"Foothills");throw new Exception("Accepted occupied directory");}catch(IOException){}
        string height=Path.Combine(dir,"High pass.grh");
        using(var writer=new BinaryWriter(File.Create(height))){
            writer.Write(0x31485247u);writer.Write(33u);writer.Write(.02f);writer.Write(-100f);writer.Write(new byte[37*37*2]);
        }
        ProjectFiles.Write(b.FileName,new {b.version,b.id,b.name,b.terrain,b.tags},false);
        b=GammaProject.Open(b.FileName);
        Check(b.forest,"Forest default for older projects");
        var objects=Path.Combine(dir,"Старая башня.grm");
        var materials=Path.Combine(dir,"Карты.grm");
        var grouped=Path.Combine(dir,"Посёлок.grm");
        using(var writer=new BinaryWriter(File.Create(grouped))){
            writer.Write(0x334d5247);writer.Write(1);writer.Write(1);writer.Write(2);
            writer.Write(0);writer.Write(3);writer.Write(1);writer.Write(new byte[24]);
            writer.Write(2080);writer.Write(2);writer.Write(-1);writer.Write(new byte[24]);
            for(int i=0;i<2;i++){
                writer.Write(0);writer.Write((float)i);writer.Write(0f);writer.Write(0f);writer.Write(1f);writer.Write(0f);
            }
            writer.Write(new byte[96]);writer.Write(1);writer.Write(new byte[32]);
        }
        Check(GammaProject.DescribeScene(grouped).Contains("объектов 2"),"GRM3 instance count");
        uint hash=2166136261u;
        foreach(byte value in File.ReadAllBytes(grouped).Take(136))hash=unchecked((hash^value)*16777619u);
        using(var writer=new BinaryWriter(File.Create(grouped+".gri"))){
            writer.Write(0x31495247);writer.Write(hash);writer.Write(new byte[12]);
            writer.Write(1);writer.Write(1);writer.Write(1);writer.Write(new byte[24576]);
        }
        Check(GammaProject.DescribeScene(grouped).Contains("блоков света 1"),"GRI1 metadata");
        a.Save(a.name,"",null,true,grouped);
        Check(File.Exists(a.ScenePath+".gri"),"GRI1 import");
        using(var writer=new BinaryWriter(File.OpenWrite(grouped+".gri"))){
            writer.Write(0x32495247);
        }
        try{GammaProject.DescribeScene(grouped);throw new Exception("Accepted truncated GRI2");}
        catch(InvalidDataException){}
        using(var file=File.OpenWrite(grouped+".gri"))file.SetLength(32+28672);
        Check(GammaProject.DescribeScene(grouped).Contains("блоков света 1"),"GRI2 metadata");
        using(var writer=new BinaryWriter(File.OpenWrite(grouped+".gri"))){
            writer.BaseStream.Position=4;writer.Write(hash^1u);
        }
        try{GammaProject.DescribeScene(grouped);throw new Exception("Accepted stale probe file");}
        catch(InvalidDataException){}
        File.Delete(grouped+".gri");
        using(var writer=new BinaryWriter(File.OpenWrite(grouped))){
            writer.BaseStream.Position=88;writer.Write(1);
        }
        try{GammaProject.DescribeScene(grouped);throw new Exception("Accepted invalid mesh ID");}
        catch(InvalidDataException){}
        using(var writer=new BinaryWriter(File.Create(materials))){
            writer.Write(0x324d5247);writer.Write(1);writer.Write(2080);writer.Write(3);writer.Write(0);
            foreach(float v in new float[]{0,0,0,1,1,1})writer.Write(v);
            writer.Write(new byte[96]);writer.Write(1);
            writer.Write(4);writer.Write(2);writer.Write(33);
            writer.Write(new byte[20+12*(8+2+1)]);
        }
        Check(GammaProject.DescribeScene(materials).Contains("материалов 1"),"GRM2 rectangular mip chain");
        foreach(int flags in new[]{33|256|512,33|128|1024,33|1024,33|128|256|1024,33|2048}){
            using(var writer=new BinaryWriter(File.OpenWrite(materials))){
                writer.BaseStream.Position=8+36+96+4+8;writer.Write(flags);
            }
            bool accepted=true;
            try{GammaProject.DescribeScene(materials);}catch(InvalidDataException){accepted=false;}
            Check(accepted==(flags==(33|256|512)||flags==(33|128|1024)),"Vegetation material flags");
        }
        using(var writer=new BinaryWriter(File.OpenWrite(materials))){
            writer.BaseStream.Position=8+36+96+4+8;writer.Write(33);
        }
        using(var f=File.OpenWrite(materials))f.SetLength(f.Length-1);
        try{GammaProject.DescribeScene(materials);throw new Exception("Accepted truncated texture");}
        catch(InvalidDataException){}
        using(var writer=new BinaryWriter(File.Create(objects))){
            writer.Write(0x314d5247);writer.Write(1);writer.Write(2080);writer.Write(3);writer.Write(0);
            foreach(float v in new float[]{0,0,0,1,1,1})writer.Write(v);
            writer.Write(new byte[60]);
        }
        a.Save("Северная долина","mountains, demo, demo",height,false,objects);
        Check(File.Exists(objects)&&File.Exists(GammaProject.Open(a.FileName).ScenePath),"Scene import");
        using(var f=File.OpenWrite(objects))f.SetLength(45);
        try{a.Save(a.name,"",height,false,objects);throw new Exception("Accepted truncated GRM");}
        catch(InvalidDataException){}
        Check(!GammaProject.Open(a.FileName).forest,"Forest option missing");
        Check(a.tags.Length==2&&File.Exists(a.TerrainPath)&&File.Exists(height),"Terrain import");
        Check(GammaProject.Open(a.FileName).id==a.id,"Lost project ID");
        using(var form=new Extensions(a.Bindings,a.id))form.SaveProject(a.Bindings);
        Check(ProjectFiles.Read<Extensions.Manifest>(a.Bindings).project==a.id,"Unlinked manifest");
        try{
            using(var other=new Extensions(a.Bindings,b.id))throw new Exception("Accepted foreign bindings");
        }catch(InvalidDataException){}
        var paths=ProjectCatalog.Scan(dir,CancellationToken.None);
        Check(paths.Count==2,"Scan isolation");
        foreach(var path in paths)catalog.Register(path,false);
        catalog.Register(a.FileName,false).favorite=true;
        catalog.Register(b.FileName,true);
        catalog.Save();
        catalog=new ProjectCatalog(library);
        Check(catalog.items.Count==2&&catalog.Filter("").First().project.id==a.id,"Favorites or deduplication");
        Check(catalog.Filter("СЕВЕР tag:demo tag:mountains").Count()==1,"Tag search");
        Check(!catalog.Filter("tag:demo tag:forest").Any(),"Tag conjunction");
        Check(catalog.Filter(dir.Replace('\\','/')).Count()==2,"Path search");
        try{ProjectCatalog.Scan(dir,new CancellationToken(true));throw new Exception("Scan cancellation");}
        catch(OperationCanceledException){}
        using(var app=new ProjectManager(root,library)){
            Check(app.Selected!=null&&app.Selected.favorite,"UI selection");
            Snapshot(app,Path.Combine(output,"manager.png"));
            using(var inspector=new Inspector(root,a))Snapshot(inspector,Path.Combine(output,"inspector.png"));
            if(File.Exists(Path.Combine(root,@".build\axr\OutputDirectory\Binaries\Release\AdvancedXRay.exe"))){
                Check(Inspector.Preview(root,a).Arguments=="-gamma_horizon_bare \""+a.TerrainPath+"\" \""+a.ScenePath+"\"","Custom start");
                Check(Inspector.Preview(root,b).Arguments=="-gamma_horizon","Default start");
                using(var old=new BinaryWriter(File.Create(b.Weather))){
                    old.Write(0x31575247);
                    foreach(int value in Atmosphere.Preset(4).Take(48))old.Write(value);
                }
                var migrated=Atmosphere.LoadProfile(b.Weather);
                Check(migrated[48]==migrated[40]&&migrated[51]==migrated[46]*3&&migrated[55]==Math.Min(100,migrated[47]),"GRW1 import");
                migrated[47]=0;
                Atmosphere.WriteProfile(b.Weather,migrated);
                Check(Atmosphere.LoadProfile(b.Weather).SequenceEqual(migrated),"Independent sky light");
                using(var old=new BinaryWriter(File.Create(b.Weather))){
                    old.Write(0x32575247);
                    foreach(int value in migrated.Take(56))old.Write(value);
                }
                var fixedSky=Atmosphere.LoadProfile(b.Weather);
                Check(fixedSky.Take(56).SequenceEqual(migrated.Take(56))&&fixedSky[57]==0&&fixedSky[60]==0&&fixedSky[71]==0,
                    "GRW2 retains manual lighting");
                for(int i=0;i<5;i++){
                    var values=Atmosphere.Preset(i);
                    Atmosphere.WriteProfile(b.Weather,values);
                    Check(Atmosphere.LoadProfile(b.Weather).SequenceEqual(values),"Weather round trip");
                }
                Check(Inspector.Preview(root,b).Arguments=="-gamma_horizon \""+b.Weather+"\"","Weather preview");
                string cube=Path.Combine(Path.GetDirectoryName(b.Weather),"verify.cube");
                string grl=Path.ChangeExtension(b.Weather,".grl");
                File.WriteAllText(cube,"LUT_3D_SIZE 2\n0 0 0\n1 0 0\n0 1 0\n1 1 0\n0 0 1\n1 0 1\n0 1 1\n1 1 1\n");
                var table=ColourTable.Import(cube);table.strength=67;table.Save(grl);
                var again=ColourTable.Load(grl);
                Check(again.size==2&&again.strength==67&&again.pixels[4]==65535&&again.pixels.SequenceEqual(table.pixels),"LUT round trip");
                File.WriteAllText(cube,"LUT_3D_SIZE 2\n0 0 0\n");
                try{ColourTable.Import(cube);throw new Exception("Short LUT accepted");}
                catch(InvalidDataException){}
                using(var form=new Atmosphere(b.Weather)){
                    for(int i=0;i<9;i++)form.ShowPage(i);
                    Snapshot(form,Path.Combine(output,"lamp.png"));
                    form.ShowPage(7);
                    Snapshot(form,Path.Combine(output,"weather.png"));
                }
                File.Copy(b.Weather,Path.Combine(output,"weather.grw"),true);
                var invalid=Atmosphere.Preset(0);invalid[31]=7;
                try{Atmosphere.WriteProfile(b.Weather,invalid);throw new Exception("Invalid weather accepted");}
                catch(InvalidDataException){}
            }
            app.Forget();
            Check(File.Exists(a.FileName)&&File.Exists(a.TerrainPath)&&new ProjectCatalog(library).items.Count==1,"Forget modified files");
        }
        var wrong=GammaProject.Open(b.FileName);
        wrong.version=34;ProjectFiles.Write(wrong.FileName,wrong,false);
        Check(new ProjectCatalog(library).items[0].issue!=null,"Unsupported project");
    }
    [STAThread] static int Main(string[] args){
        Application.EnableVisualStyles();
        bool test=args.Length==2;
        try{
            if(test){Verify(args[0],args[1]);return 0;}
            if(args.Length==3&&args[1]=="--inspect"){
                using(var form=new Inspector(args[0],GammaProject.Open(args[2])))Application.Run(form);
                return 0;
            }
            string library=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),"Gamma-Ray");
            using(var app=new ProjectManager(args[0],library))Application.Run(app);
            return 0;
        }catch(Exception e){
            if(test)File.WriteAllText(Path.Combine(args[1],"error.txt"),e.ToString());
            else MessageBox.Show(e.Message,"Gamma-Ray");
            return 1;
        }
    }
}
