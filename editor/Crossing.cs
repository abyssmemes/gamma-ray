using System;
using System.Diagnostics;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.IO;
using System.Linq;
using System.Text;
using System.Web.Script.Serialization;
using System.Windows.Forms;

// A small, standalone plan view of the Zaton road. All XY drawing uses one
// transform to the engine XZ plane. The vertical Y coordinate stays explicit.
class Crossing : Form
{
#pragma warning disable 0649 // Scene fields are populated by JavaScriptSerializer.
    public class Node { public string id, uuid; public double[] position; }
    public class Zone { public string id; public int[] rect; }
    public class Passage { public string id, from, to; public double[] a,b; }
    public class Scene {
        public int version,chunkSize;
        public string world,level,start,finish;
        public int[] bounds;
        public Zone[] regions,navTiles;
        public Passage[] passages;
        public Node[] entities;
        public string[][] links;
    }
#pragma warning restore 0649
    static readonly JavaScriptSerializer json=new JavaScriptSerializer();
    static readonly Color paper=Color.FromArgb(232,240,237), ink=Color.FromArgb(23,43,47);
    static readonly Color orange=Color.FromArgb(255,133,42), aqua=Color.FromArgb(124,216,212);
    readonly Font body=new Font("Segoe UI",10), code=new Font("Consolas",10),
        title=new Font("Segoe UI Semibold",17), bold=new Font("Segoe UI Semibold",11),
        uuidFont=new Font("Consolas",8.5f);
    readonly NumericUpDown[] fields=new NumericUpDown[3];
    readonly Button start=new Button();
    readonly ToolTip tips=new ToolTip();
    readonly string root,dir;
    readonly Rectangle plan=new Rectangle(0,66,692,578);
    Scene scene;
    Node selected;
    bool editing,dragging,dirty;
    Point offset;
    string status="";
    const float unit=45;
    const double cx=254.85,cz=546;
    static Point Map(double x,double z) {
        return new Point(346+(int)Math.Round((x-cx)*unit),355-(int)Math.Round((z-cz)*unit));
    }
    static Point Map(Node n) {return Map(n.position[0],n.position[2]);}
    Node Find(string uuid){return scene.entities.Single(n=>n.uuid==uuid);}
    static Scene Read(string filename){return json.Deserialize<Scene>(File.ReadAllText(filename));}
    void LabelAt(Graphics g,string text,Font font,Color color,float x,float y) {
        using(var brush=new SolidBrush(color))g.DrawString(text,font,brush,x,y);
    }
    Button ActionButton(Button b,string text,int top,Color fill,Color fg,Action fn){
        b.Text=text;
        b.FlatStyle=FlatStyle.Flat; b.FlatAppearance.BorderSize=0;
        b.SetBounds(718,top,278,40); b.BackColor=fill; b.ForeColor=fg;
        b.Font=bold; b.Cursor=Cursors.Hand;
        b.Click+=(s,e)=>fn(); Controls.Add(b);return b;
    }
    public Crossing(string project,string directory,bool test){
        root=project;dir=directory;
        Directory.CreateDirectory(dir);
        string local=Path.Combine(dir,"road.json");
        scene=Read(!test && File.Exists(local)?local:Path.Combine(root,@"worlds\road.json"));
        Text="Gamma-Ray   /   Crossing";
        Icon=new Icon(Path.Combine(root,@"branding\gamma-ray.ico"));
        AutoScaleMode=AutoScaleMode.None; FormBorderStyle=FormBorderStyle.FixedSingle;
        StartPosition=FormStartPosition.CenterScreen; MaximizeBox=false;
        ClientSize=new Size(1022,686); DoubleBuffered=true; BackColor=paper; KeyPreview=true;
        for(int i=0;i<3;i++){
            int axis=i;
            var field=fields[i]=new NumericUpDown();
            field.SetBounds(767,201+i*41,201,28);
            field.Font=new Font("Consolas",12);
            field.DecimalPlaces=3; field.Increment=0.01m;
            field.Minimum=-1000; field.Maximum=1000;
            field.ValueChanged+=(sender,e)=>{
                if(editing)return;
                Change(axis,(double)field.Value);
                Invalidate();
            };
            Controls.Add(field);
        }
        ActionButton(start,"Назначить стартом",341,Color.FromArgb(195,218,212),ink,SetStart);
        var extensions=ActionButton(new Button(),"Расширения мода",13,aqua,ink,()=>{
            using(var form=new Extensions())form.ShowDialog(this);
        });
        extensions.SetBounds(802,13,194,40);
        ActionButton(new Button(),"Сохранить маршрут",526,ink,Color.White,SaveInteractive);
        ActionButton(new Button(),"Отменить изменения",576,Color.FromArgb(217,228,224),ink,()=>{
            scene=Read(File.Exists(local)?local:Path.Combine(root,@"worlds\road.json"));
            dirty=false;status="";SelectPoint(Find(scene.start));
        });
        KeyDown+=(s,e)=>{if(e.Control && e.KeyCode==Keys.S){e.SuppressKeyPress=true;SaveInteractive();}};
        FormClosing+=(s,e)=>{
            if(!test && dirty && MessageBox.Show("Закрыть без сохранения?","Gamma-Ray",
                MessageBoxButtons.YesNo,MessageBoxIcon.Question)!=DialogResult.Yes) e.Cancel=true;
        };
        SelectPoint(Find(scene.start));
    }
    void Change(int axis,double value){
        foreach(var p in scene.passages){
            if(p.a.SequenceEqual(selected.position))p.a[axis]=value;
            if(p.b.SequenceEqual(selected.position))p.b[axis]=value;
        }
        selected.position[axis]=value;
        dirty=true;status="Есть изменения";
    }
    void SelectPoint(Node node){
        selected=node;
        editing=true;
        for(int i=0;i<3;i++)fields[i].Value=(decimal)node.position[i];
        editing=false;
        start.Enabled=node.uuid!=scene.finish && node.uuid!=scene.start;
        start.Text=node.uuid==scene.finish?"Финиш":node.uuid==scene.start?"Стартовая точка":"Назначить стартом";
        tips.SetToolTip(start,node.uuid);
        Invalidate();
    }
    void SetStart(){
        if(selected.uuid==scene.finish)return;
        scene.start=selected.uuid; dirty=true;status="Старт изменён";SelectPoint(selected);
    }
    void SaveInteractive(){
        try { SaveProject(); }
        catch(Exception ex){MessageBox.Show(ex.Message,"Проверьте маршрут",MessageBoxButtons.OK,MessageBoxIcon.Warning);}
    }
    void SaveProject(){
        string source=Path.Combine(dir,"road.json"),tmp=source+".tmp";
        File.WriteAllText(tmp,json.Serialize(scene),new UTF8Encoding(false));
        var info=new ProcessStartInfo("node.exe","tools/road.mjs \""+tmp+"\" \""+Path.Combine(dir,"gamma-road.grc")+"\"");
        info.WorkingDirectory=root;info.CreateNoWindow=true;info.UseShellExecute=false;
        info.RedirectStandardError=true;
        using(var process=Process.Start(info)){
            string error=process.StandardError.ReadToEnd();
            process.WaitForExit();
            if(process.ExitCode!=0)throw new InvalidDataException(error);
        }
        if(File.Exists(source)) File.Replace(tmp,source,source+".bak");
        else File.Move(tmp,source);
        File.WriteAllText(Path.Combine(dir,"gamma-road.start"),scene.start+"\n",new UTF8Encoding(false));
        dirty=false;status="Сохранено. Запустите Crossing.";Invalidate();
    }
    protected override void OnMouseDown(MouseEventArgs e){
        base.OnMouseDown(e);
        if(e.Button!=MouseButtons.Left || !plan.Contains(e.Location))return;
        foreach(var node in scene.entities){
            var p=Map(node);
            if(Math.Pow(p.X-e.X,2)+Math.Pow(p.Y-e.Y,2)>15*15)continue;
            SelectPoint(node); offset=new Point(p.X-e.X,p.Y-e.Y);
            Capture=true;dragging=true;break;
        }
    }
    protected override void OnMouseMove(MouseEventArgs e){
        base.OnMouseMove(e);
        if(!dragging || !Capture || !plan.Contains(e.Location))return;
        Change(0,Math.Round(cx+(e.X+offset.X-346)/(double)unit,3));
        Change(2,Math.Round(cz-(e.Y+offset.Y-355)/(double)unit,3));
        SelectPoint(selected);
    }
    protected override void OnMouseUp(MouseEventArgs e){
        base.OnMouseUp(e); dragging=false;Capture=false;
    }
    protected override void OnPaint(PaintEventArgs e){
        base.OnPaint(e);
        Graphics g=e.Graphics;
        g.SmoothingMode=SmoothingMode.AntiAlias;
        g.TextRenderingHint=System.Drawing.Text.TextRenderingHint.ClearTypeGridFit;
        using(var b=new SolidBrush(ink))g.FillRectangle(b,0,0,Width,66);
        g.DrawIcon(Icon,new Rectangle(20,12,42,42));
        LabelAt(g,"Gamma-Ray",title,Color.White,75,15);
        LabelAt(g,"Затон   /   Crossing",bold,paper,261,23);
        var state=g.Save();g.SetClip(plan);
        using(var b=new SolidBrush(Color.FromArgb(29,55,57)))g.FillRectangle(b,plan);
        foreach(var r in scene.regions){
            var a=Map(r.rect[0],r.rect[3]);var b=Map(r.rect[2],r.rect[1]);
            if(r==scene.regions[0])using(var fill=new SolidBrush(Color.FromArgb(57,74,69)))
                g.FillRectangle(fill,a.X,a.Y,b.X-a.X,b.Y-a.Y);
        }
        using(var thin=new Pen(Color.FromArgb(22,215,236,230)))
        using(var thick=new Pen(Color.FromArgb(80,180,211,203))){
            for(int x=247;x<=263;x++){
                int sx=Map(x,cz).X;
                g.DrawLine(x%scene.chunkSize==0?thick:thin,sx,66,sx,644);
            }
            for(int z=539;z<=553;z++){
                int sy=Map(cx,z).Y;
                g.DrawLine(z%scene.chunkSize==0?thick:thin,0,sy,692,sy);
                if(z%2==0)LabelAt(g,z.ToString(),code,paper,12,sy-17);
            }
        }
        int split=Map(cx,scene.regions[0].rect[1]).Y;
        int seam=Map(cx,scene.navTiles[0].rect[1]).Y;
        using(var p=new Pen(orange,2))g.DrawLine(p,0,split,692,split);
        using(var p=new Pen(aqua,2)){p.DashStyle=DashStyle.Dash;g.DrawLine(p,0,seam,692,seam);}
        LabelAt(g,scene.regions[0].id,bold,orange,64,split-30);
        LabelAt(g,scene.regions[1].id,bold,orange,64,split+7);
        LabelAt(g,scene.navTiles[0].id,bold,aqua,591,seam-30);
        LabelAt(g,scene.navTiles[1].id,bold,aqua,591,seam+7);
        using(var p=new Pen(Color.FromArgb(30,255,250,222),32))
        using(var line=new Pen(paper,3)){
            p.StartCap=p.EndCap=LineCap.Round;
            foreach(var edge in scene.links){
                Point a=Map(Find(edge[0])),b=Map(Find(edge[1]));
                g.DrawLine(p,a,b);g.DrawLine(line,a,b);
            }
        }
        foreach(var n in scene.entities){
            Point p=Map(n);
            using(var fill=new SolidBrush(n.uuid==scene.start?orange:paper)){
                g.FillEllipse(fill,p.X-7,p.Y-7,14,14);
                if(n==selected)using(var pen=new Pen(orange,2))g.DrawEllipse(pen,p.X-13,p.Y-13,26,26);
            }
            LabelAt(g,n.id,code,n==selected?orange:paper,p.X+24,p.Y-9);
        }
        LabelAt(g,"+Z",code,paper,642,87);
        g.DrawLine(Pens.White,650,114,650,147);g.DrawLine(Pens.White,650,114,645,120);g.DrawLine(Pens.White,650,114,655,120);
        g.DrawLine(Pens.White,36,607,126,607);
        LabelAt(g,"2 м",code,paper,64,582);
        g.Restore(state);
        LabelAt(g,"Выбранная точка",body,ink,718,90);
        LabelAt(g,selected.id,title,ink,716,111);
        LabelAt(g,selected.uuid,uuidFont,ink,718,152);
        for(int i=0;i<3;i++)LabelAt(g,"XYZ"[i].ToString(),bold,ink,718,202+41*i);
        LabelAt(g,"Высота задаётся по оси Y, в метрах.",body,ink,718,313);
        LabelAt(g,"Высоты точек",bold,ink,718,402);
        var path=scene.entities.OrderByDescending(n=>n.position[2]).ToArray();
        double max=path.Max(n=>n.position[1]),min=path.Min(n=>n.position[1]);
        Point? prev=null;
        for(int i=0;i<path.Length;i++){
            Point pt=new Point(724+i*262/(path.Length-1),442+(int)(55*(max-path[i].position[1])/Math.Max(.001,max-min)));
            if(prev.HasValue)using(var pen=new Pen(ink,2))g.DrawLine(pen,prev.Value,pt);
            using(var fill=new SolidBrush(path[i]==selected?orange:ink))g.FillEllipse(fill,pt.X-5,pt.Y-5,10,10);
            prev=pt;
        }
        LabelAt(g,"Перетащите точку мышью. Оранжевая линия — район, пунктир — граф.",body,ink,16,656);
        LabelAt(g,status,body,ink,718,651);
    }
    // Replay the same mouse handlers and save path on an isolated copy, never the user's scene.
    protected override bool ShowWithoutActivation {get{return !ShowInTaskbar;}}
    void Verify(){
        ShowInTaskbar=false; Opacity=0; Show();
        var node=scene.entities.Single(n=>n.id=="gate");
        SelectPoint(scene.entities[0]);SetStart();
        Point pos=Map(node);
        OnMouseDown(new MouseEventArgs(MouseButtons.Left,1,pos.X,pos.Y,0));
        OnMouseMove(new MouseEventArgs(MouseButtons.Left,0,pos.X+12,pos.Y,0));
        OnMouseUp(new MouseEventArgs(MouseButtons.Left,1,pos.X+12,pos.Y,0));
        SetStart();SaveProject();
        var loaded=Read(Path.Combine(dir,"road.json"));
        if(loaded.start!=node.uuid || loaded.entities.Single(n=>n.uuid==node.uuid).position[0]!=node.position[0]
            || Map(node).X!=pos.X+12)throw new InvalidDataException("Failed selection or save");
        scene=loaded;SelectPoint(Find(loaded.start));
        using(var image=new Bitmap(ClientSize.Width,ClientSize.Height)){
            using(var g=Graphics.FromImage(image)){
                g.Clear(paper);
                OnPaint(new PaintEventArgs(g,ClientRectangle));
            }
            foreach(Control child in Controls)child.DrawToBitmap(image,child.Bounds);
            image.Save(Path.Combine(dir,"editor.png"),System.Drawing.Imaging.ImageFormat.Png);
        }
    }
    [STAThread] static int Main(string[] args){
        Application.EnableVisualStyles();
        bool check=args.Length>2 && args[2]=="--verify";
        bool extensions=args.Length>2 && args[2]=="--verify-extensions";
        try{
            if(args.Length>2 && args[2]=="--extensions"){
                using(var form=new Extensions())Application.Run(form);
                return 0;
            }
            if(extensions){
                using(var form=new Extensions())form.Verify(args[0],args[1]);
                return 0;
            }
            using(var app=new Crossing(args[0],args[1],check)){
                if(check)app.Verify();else Application.Run(app);
            }
            return 0;
        }catch(Exception e){
            if(check||extensions)File.WriteAllText(Path.Combine(args[1],"error.txt"),e.ToString());
            else MessageBox.Show(e.Message,"Gamma-Ray");
            return 1;
        }
    }
}
