using System;
using System.Collections.Generic;
using System.IO;
using System.Globalization;
using System.Text;
using System.Linq;
using System.Drawing;
using System.Windows.Forms;

// The .grm.lights stream uses metres and linear RGB, just like GammaLightGrid.
sealed class LightDocument {
    internal const int Limit=64;
    internal readonly List<float[]> rows=new List<float[]>();
    readonly List<string> comments=new List<string>();
    static readonly float[] min={-1000000,-1000000,-1000000,.05f,0,0,0,0};
    static readonly float[] max={1000000,1000000,1000000,2048,1,1,1,4096};
    static readonly CultureInfo inv=CultureInfo.InvariantCulture;
    byte[] original;
    internal static string Format(float v){return v.ToString("R",inv);}
    internal static float Parse(string text,int col,int line){
        float number;
        if(!Single.TryParse(text.Replace(',','.'),NumberStyles.Float,inv,out number)
            ||!(number>=min[col]&&number<=max[col]))
            throw new InvalidDataException(String.Format("Строка {0}, столбец {1}. Введите число от {2} до {3}.",
                line,col+1,Format(min[col]),Format(max[col])));
        return number;
    }
    static byte[] Snapshot(string path){
        if(!File.Exists(path))return null;
        if(new FileInfo(path).Length>1024*1024)throw new InvalidDataException("Файл источников превышает 1 МиБ.");
        return File.ReadAllBytes(path);
    }
    internal static LightDocument Read(string path){
        var doc=new LightDocument();doc.original=Snapshot(path);
        if(doc.original==null)return doc;
        using(var input=new StringReader(new UTF8Encoding(false,true).GetString(doc.original))){
            int line=0;string text;
            while((text=input.ReadLine())!=null){
                line++;
                if(Encoding.UTF8.GetByteCount(text)>512)throw new InvalidDataException("Слишком длинная строка "+line);
                int hash=text.IndexOf('#');
                if(hash>=0){doc.comments.Add(text.Substring(hash));text=text.Substring(0,hash);}
                if(text.Any(c=>"0123456789+-.eE \t\v\f".IndexOf(c)<0))
                    throw new InvalidDataException("В файле используйте точку и пробелы. Строка "+line);
                string[] fields=text.Split((char[])null,StringSplitOptions.RemoveEmptyEntries);
                if(fields.Length==0)continue;
                if(fields.Length!=8||doc.rows.Count>=Limit)
                    throw new InvalidDataException("Допустимо до 64 источников по 8 чисел. Проверьте строку "+line);
                doc.rows.Add(fields.Select((value,index)=>Parse(value,index,line)).ToArray());
            }
        }
        return doc;
    }
    internal void Save(string path){
        if(rows.Count>Limit)throw new InvalidDataException("Допустимо до 64 источников.");
        var data=new StringBuilder();
        foreach(string note in comments)data.AppendLine(note);
        for(int line=0;line<rows.Count;line++){
            var values=rows[line];
            if(values.Length!=8)throw new InvalidDataException("Для источника нужны 8 значений.");
            for(int j=0;j<8;j++)Parse(Format(values[j]),j,line+1);
            data.AppendLine(String.Join(" ",values.Select(Format)));
        }
        var bytes=new UTF8Encoding(false).GetBytes(data.ToString());
        if(bytes.Length>1024*1024)throw new InvalidDataException("После сохранения файл превысит 1 МиБ.");
        var disk=Snapshot(path);
        if(disk==null?original!=null:original==null||!disk.SequenceEqual(original))
            throw new IOException("Файл изменился на диске. Откройте источники заново.");
        string temp=path+"."+Guid.NewGuid().ToString("N")+".tmp";
        try{
            File.WriteAllBytes(temp,bytes);
            if(disk==null)File.Move(temp,path);else File.Replace(temp,path,null);
            original=bytes;
        }finally{if(File.Exists(temp))File.Delete(temp);}
    }
}

sealed class ClusterLights : StudioWindow {
    readonly DataGridView grid=new DataGridView();
    readonly LightDocument document;
    readonly Label status;
    bool dirty;
    internal ClusterLights(string path){
        document=LightDocument.Read(path);
        Studio.Setup(this,"Источники света",884,558);
        Studio.Text(this,"Источники света",24,12,570,45,20,Studio.Paper,true);
        Studio.Text(this,Path.GetFileName(path),26,57,826,25,10,Studio.Mint);
        Studio.Text(this,"Координаты и радиус в метрах. Линейные RGB от 0 до 1. Мощность 0 отключает лампу.",
            26,83,842,26,10,Studio.Faint);
        grid.SetBounds(26,120,832,304);
        grid.AutoGenerateColumns=false;
        grid.AllowUserToAddRows=grid.AllowUserToDeleteRows=grid.AllowUserToResizeRows=false;
        grid.BackgroundColor=Studio.Panel;grid.BorderStyle=BorderStyle.None;
        grid.GridColor=Studio.Ink;grid.MultiSelect=false;grid.RowHeadersVisible=false;
        grid.EnableHeadersVisualStyles=false;grid.ColumnHeadersHeight=34;grid.RowTemplate.Height=29;
        grid.ColumnHeadersDefaultCellStyle.BackColor=Studio.Panel;
        grid.ColumnHeadersDefaultCellStyle.ForeColor=Studio.Mint;
        grid.DefaultCellStyle.BackColor=Studio.Panel;grid.DefaultCellStyle.ForeColor=Studio.Paper;
        grid.DefaultCellStyle.SelectionBackColor=Studio.Mint;grid.DefaultCellStyle.SelectionForeColor=Studio.Ink;
        grid.SelectionMode=DataGridViewSelectionMode.FullRowSelect;
        grid.AutoSizeColumnsMode=DataGridViewAutoSizeColumnsMode.Fill;
        foreach(string name in new[]{"X","Y","Z","Радиус","R","G","B","Мощность"}){
            int c=grid.Columns.Add(name,name);
            grid.Columns[c].SortMode=DataGridViewColumnSortMode.NotSortable;
            grid.Columns[c].FillWeight=c>=4&&c<=6?76:115;
        }
        Controls.Add(grid);
        foreach(var point in document.rows)Insert(point);
        status=Studio.Text(this,"",26,433,820,33,10,Studio.Faint);
        grid.CellValueChanged+=(s,e)=>{dirty=true;RefreshStatus();};
        grid.CurrentCellDirtyStateChanged+=(s,e)=>{if(grid.IsCurrentCellDirty)dirty=true;};
        Studio.Action(this,"Добавить",26,485,134,()=>{
            Add(new float[]{0,2,0,6,1,.7f,.4f,2});
        });
        Studio.Action(this,"Дублировать",170,485,145,()=>{
            if(grid.CurrentRow!=null)Add(Values(grid.CurrentRow));
        });
        Studio.Action(this,"Удалить",325,485,100,()=>{
            if(grid.CurrentRow==null)return;
            grid.Rows.RemoveAt(grid.CurrentRow.Index);dirty=true;RefreshStatus();
        });
        Studio.Action(this,"В R4…",435,485,92,()=>{
            if(!grid.EndEdit())throw new InvalidDataException("Завершите ввод значения.");
            var values=grid.Rows.Cast<DataGridViewRow>().Select(Values).ToList();
            string dir=Studio.PickFolder(this,"Папка уровня R4 для gamma.lights",Path.GetDirectoryName(path));
            if(dir==null)return;
            string target=Path.Combine(dir,"gamma.lights");
            var output=LightDocument.Read(target);
            if(File.Exists(target)&&MessageBox.Show(this,"Заменить источники в "+target+"?","Gamma-Ray",
                MessageBoxButtons.YesNo,MessageBoxIcon.Question)!=DialogResult.Yes)return;
            output.rows.Clear();output.rows.AddRange(values);output.Save(target);
            status.Text="Экспортировано в "+target;
        });
        CancelButton=Studio.Action(this,"Закрыть",535,485,120,Close);
        Studio.Action(this,"Сохранить",666,485,192,()=>{
            if(!grid.EndEdit())throw new InvalidDataException("Завершите ввод значения.");
            var rows=grid.Rows.Cast<DataGridViewRow>().Select(Values).ToList();
            document.rows.Clear();document.rows.AddRange(rows);document.Save(path);
            dirty=false;RefreshStatus();
        },true);
        FormClosing+=(s,e)=>{
            if(dirty&&MessageBox.Show(this,"Закрыть без сохранения источников?","Gamma-Ray",
                MessageBoxButtons.YesNo,MessageBoxIcon.Question)!=DialogResult.Yes)e.Cancel=true;
        };
        dirty=false;RefreshStatus();
    }
    void RefreshStatus(){
        status.Text=String.Format("{0} из 64   ·   {1}",grid.Rows.Count,
            dirty?"Есть несохранённые изменения":"Horizon обновляет источники после сохранения.");
    }
    float[] Values(DataGridViewRow row){
        var result=new float[8];
        for(int i=0;i<8;i++){
            try{result[i]=LightDocument.Parse(Convert.ToString(row.Cells[i].Value),i,row.Index+1);}
            catch(InvalidDataException){grid.CurrentCell=row.Cells[i];throw;}
        }
        return result;
    }
    void Insert(float[] values){
        int i=grid.Rows.Add(values.Select(x=>(object)LightDocument.Format(x)).ToArray());
        grid.CurrentCell=grid.Rows[i].Cells[0];
    }
    void Add(float[] values){
        if(grid.Rows.Count>=LightDocument.Limit)throw new InvalidOperationException("Уже добавлено 64 источника.");
        Insert(values);dirty=true;RefreshStatus();
    }
}
