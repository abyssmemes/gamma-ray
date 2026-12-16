using System;
using System.IO;
using System.Text;
using System.Drawing;
using System.Linq;
using System.Collections.Generic;
using System.Text.RegularExpressions;
using System.Web.Script.Serialization;
using System.Windows.Forms;

// Editor-side declarations only. Loading a project never executes its code.
sealed class Extensions : Form {
    public class Binding {
        public string id,source,handler,scope,offline;
    }
    public class Manifest {
        public int version=1;
        public string project;
        public Binding[] bindings;
    }
    static readonly string[] sources={"pose.sample","world.record","ui.message"};
    static readonly string[] scopes={"local","project","region"};
    static readonly string[] modes={"disable","local","queue"};
    static readonly JavaScriptSerializer json=new JavaScriptSerializer();
    readonly TextBox project=new TextBox();
    readonly DataGridView grid=new DataGridView();
    readonly Label status=new Label();
    readonly Color ink=Color.FromArgb(23,43,47),teal=Color.FromArgb(141,220,206);
    bool dirty=false;

    static void Validate(Manifest m){
        const string key=@"\A[a-z][a-z0-9_-]{0,47}\z";
        if(m==null || m.version!=1 || !Regex.IsMatch(m.project??"",key) || m.bindings==null)
            throw new InvalidDataException("Нужен ID проекта латиницей в нижнем регистре и формат версии 1.");
        var ids=new HashSet<string>();
        foreach(var b in m.bindings){
            if(b==null || !Regex.IsMatch(b.id??"",key) || !ids.Add(b.id))
                throw new InvalidDataException("У каждого расширения должен быть уникальный ID латиницей.");
            if(!sources.Contains(b.source)||!scopes.Contains(b.scope)||!modes.Contains(b.offline))
                throw new InvalidDataException("Выберите источник, область и поведение без сети.");
            if(!Regex.IsMatch(b.handler??"",@"\A[a-zA-Z_]\w*(\.[a-zA-Z_]\w*)+\z"))
                throw new InvalidDataException("Задайте обработчик в виде module.function.");
            if(b.scope=="local" && b.offline!="local")
                throw new InvalidDataException("Для локальной области выберите local в столбце «Без сети».");
        }
    }
    void LoadProject(string path){
        var data=json.Deserialize<Manifest>(File.ReadAllText(path,Encoding.UTF8));
        Validate(data);
        project.Text=data.project;
        grid.Rows.Clear();
        foreach(var b in data.bindings)grid.Rows.Add(b.id,b.source,b.handler,b.scope,b.offline);
        status.Text=path;dirty=false;
    }
    Manifest Current(){
        grid.EndEdit();
        var entries=grid.Rows.Cast<DataGridViewRow>().Where(r=>!r.IsNewRow).Select(r=>new Binding{
            id=Convert.ToString(r.Cells[0].Value),source=Convert.ToString(r.Cells[1].Value),
            handler=Convert.ToString(r.Cells[2].Value),scope=Convert.ToString(r.Cells[3].Value),
            offline=Convert.ToString(r.Cells[4].Value)
        }).ToArray();
        var data=new Manifest{project=project.Text.Trim(),bindings=entries};
        Validate(data);
        return data;
    }
    internal void SaveProject(string path){
        var data=Current();
        File.WriteAllText(path,json.Serialize(data)+Environment.NewLine,new UTF8Encoding(false));
        dirty=false;status.Text=path;
    }
    bool Discard(){
        return !dirty || MessageBox.Show(this,"Продолжить без сохранения изменений?","Gamma-Ray",
            MessageBoxButtons.YesNo,MessageBoxIcon.Question)==DialogResult.Yes;
    }
    void Tool(string title,int left,int width,Action action){
        var b=new Button{Text=title,BackColor=ink,ForeColor=Color.White,FlatStyle=FlatStyle.Flat};
        b.FlatAppearance.BorderSize=0;b.SetBounds(left,406,width,40);
        b.Click+=(s,e)=>{try{action();}catch(Exception ex){MessageBox.Show(this,ex.Message,"Расширения",MessageBoxButtons.OK,MessageBoxIcon.Warning);}};
        Controls.Add(b);
    }
    void Choice(string label,string[] items,int width){
        var c=new DataGridViewComboBoxColumn{HeaderText=label,Width=width,FlatStyle=FlatStyle.Flat};
        c.Items.AddRange(items);
        grid.Columns.Add(c);
    }
    public Extensions(string linkedFile=null,string lockedId=null){
        Text="Gamma-Ray  /  Расширения мода";ClientSize=new Size(935,498);
        MaximizeBox=false;FormBorderStyle=FormBorderStyle.FixedDialog;
        StartPosition=FormStartPosition.CenterParent;
        Font=new Font("Segoe UI",10);BackColor=Color.FromArgb(232,240,237);ForeColor=ink;
        AutoScaleMode=AutoScaleMode.None;
        var label=new Label{Text="ID проекта",AutoSize=true,Location=new Point(22,24)};
        project.SetBounds(120,20,245,28);
        var hint=new Label{Text="Описание модуля   /   Lua и сеть не запускаются",AutoSize=true,Location=new Point(452,24)};
        grid.SetBounds(24,69,887,280);
        grid.AllowUserToAddRows=false;grid.AllowUserToResizeRows=false;
        grid.RowHeadersVisible=false;grid.BorderStyle=BorderStyle.None;
        grid.BackgroundColor=Color.White;grid.RowTemplate.Height=34;grid.ColumnHeadersHeight=36;
        grid.EnableHeadersVisualStyles=false;grid.ColumnHeadersDefaultCellStyle.BackColor=ink;
        grid.ColumnHeadersDefaultCellStyle.ForeColor=Color.White;
        grid.DefaultCellStyle.SelectionBackColor=teal;grid.DefaultCellStyle.SelectionForeColor=ink;
        grid.Columns.Add("id","ID расширения");grid.Columns[0].Width=166;
        Choice("Источник",sources,155);
        grid.Columns.Add("handler","Обработчик Lua");grid.Columns[2].Width=286;
        Choice("Область",scopes,130);Choice("Без сети",modes,126);
        var tips=new Label{Text="pose.sample — движение     /     world.record — запись в мире     /     ui.message — сообщение интерфейса",
            Location=new Point(23,361),AutoSize=true};
        status.Text="Создайте описание или откройте файл проекта.";status.SetBounds(22,460,891,28);status.AutoEllipsis=true;
        Controls.AddRange(new Control[]{label,project,hint,grid,tips,status});
        Tool("+ Добавить",24,120,()=>{int i=grid.Rows.Add("","pose.sample","","local","local");grid.CurrentCell=grid.Rows[i].Cells[0];});
        Tool("Удалить",152,110,()=>{if(grid.CurrentRow!=null)grid.Rows.RemoveAt(grid.CurrentRow.Index);});
        Tool("Проверить",452,125,()=>{status.Text="Проверено расширений — "+Current().bindings.Length;});
        const string filter="Описание мода (*.json)|*.json";
        if(linkedFile==null)Tool("Открыть",585,123,()=>{
            using(var d=new OpenFileDialog{Filter=filter})if(Discard()&&d.ShowDialog(this)==DialogResult.OK)LoadProject(d.FileName);
        });
        if(linkedFile==null)Tool("Сохранить как…",716,195,()=>{
            var data=Current();
            using(var d=new SaveFileDialog{Filter=filter,FileName=data.project+".extensions.json",DefaultExt="json"})
                if(d.ShowDialog(this)==DialogResult.OK)SaveProject(d.FileName);
        });
        if(linkedFile!=null){
            if(File.Exists(linkedFile))LoadProject(linkedFile);
            else{project.Text=lockedId;status.Text=linkedFile;}
            if(project.Text!=lockedId)throw new InvalidDataException("Расширения принадлежат другому проекту.");
            project.ReadOnly=true;
            Tool("Сохранить",716,195,()=>SaveProject(linkedFile));
        }
        project.TextChanged+=(s,e)=>dirty=true;grid.CellValueChanged+=(s,e)=>dirty=true;
        grid.RowsAdded+=(s,e)=>dirty=true;grid.RowsRemoved+=(s,e)=>dirty=true;
        FormClosing+=(s,e)=>{grid.EndEdit();if(!Discard())e.Cancel=true;};
    }
    public void Verify(string root,string dir){
        LoadProject(Path.Combine(root,@"examples\undead-unluck.extensions.json"));
        if(Current().bindings.Length!=3)throw new Exception("Missing sample declarations");
        grid.Rows.Clear();
        project.Text="sample_mod";
        for(int i=0;i<3;++i)grid.Rows.Add("feature"+i,sources[i],"demo.handle"+i,scopes[i],i==0?"local":"disable");
        string file=Path.Combine(dir,"sample.extensions.json");
        var expected=json.Serialize(Current());
        SaveProject(file);
        LoadProject(file);
        if(json.Serialize(Current())!=expected)throw new Exception("Extension round trip failed");
        grid.Rows[2].Cells[0].Value="feature0";
        try{Current();throw new Exception("Accepted duplicate ID");}catch(InvalidDataException){}
        dirty=false;
    }
}
