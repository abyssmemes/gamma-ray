using System;
using System.Globalization;
using System.IO;
using System.Windows.Forms;

// Display-referred RGB. File order is red fastest, then green, then blue.
sealed class ColourTable {
    internal int size,strength=100;
    internal ushort[] pixels;
    const int magic=0x314c5247;
    static float Number(string s){
        float f;
        if(!float.TryParse(s,NumberStyles.Float,CultureInfo.InvariantCulture,out f)||!(f>=0&&f<=1))
            throw new InvalidDataException("Значения LUT должны быть в диапазоне 0–1.");
        return f;
    }
    internal static ColourTable Import(string path){
        if(new FileInfo(path).Length>16777216)throw new InvalidDataException("Файл больше 16 МиБ.");
        var t=new ColourTable();
        int k=0;
        foreach(string line in File.ReadLines(path)){
            string s=line.Split('#')[0].Trim();
            if(s.Length==0)continue;
            string[] f=s.Split((char[])null,StringSplitOptions.RemoveEmptyEntries);
            if(f[0]=="TITLE")continue;
            if(f[0]=="DOMAIN_MIN"||f[0]=="DOMAIN_MAX"){
                float v=f[0]=="DOMAIN_MIN"?0:1;
                if(f.Length!=4||Number(f[1])!=v||Number(f[2])!=v||Number(f[3])!=v)
                    throw new InvalidDataException("Поддерживается только диапазон RGB 0–1.");
                continue;
            }
            if(f[0]=="LUT_3D_SIZE"){
                if(t.pixels!=null||f.Length!=2||!int.TryParse(f[1],out t.size)||t.size<2||t.size>65)
                    throw new InvalidDataException("Размер таблицы должен быть от 2 до 65.");
                t.pixels=new ushort[t.size*t.size*t.size*4];
                continue;
            }
            if(t.pixels==null||f.Length!=3||k>=t.pixels.Length)
                throw new InvalidDataException("Ожидается трёхмерная таблица .cube без одномерного преобразования.");
            foreach(var value in f)t.pixels[k++]=(ushort)Math.Round(Number(value)*65535);
            t.pixels[k++]=65535;
        }
        if(t.pixels==null||k!=t.pixels.Length)throw new InvalidDataException("Таблица цветов неполная.");
        return t;
    }
    internal static ColourTable Load(string file){
        using(var r=new BinaryReader(File.OpenRead(file))){
            if(r.ReadInt32()!=magic)throw new InvalidDataException("Неверный заголовок GRL1.");
            var t=new ColourTable{size=r.ReadInt32(),strength=r.ReadInt32()};
            int n=t.size;
            if(n<2||n>65||t.strength<0||t.strength>100||r.BaseStream.Length!=12+8*n*n*n)
                throw new InvalidDataException("Неверный размер GRL1.");
            t.pixels=new ushort[4*n*n*n];
            for(int i=0;i<t.pixels.Length;i++)t.pixels[i]=r.ReadUInt16();
            return t;
        }
    }
    internal void Save(string file){
        string temp=file+"."+Guid.NewGuid().ToString("N")+".tmp";
        try{
            using(var w=new BinaryWriter(File.Open(temp,FileMode.CreateNew,FileAccess.Write))){
                w.Write(magic);w.Write(size);w.Write(strength);
                foreach(ushort v in pixels)w.Write(v);
            }
            if(File.Exists(file))File.Replace(temp,file,null);
            else File.Move(temp,file);
        }finally{if(File.Exists(temp))File.Delete(temp);}
    }
    internal static void Edit(Form parent,string weather){
        string file=Path.ChangeExtension(weather,".grl");
        ColourTable t=null;
        string message="Таблица не выбрана";
        if(File.Exists(file)){
            try{t=Load(file);message="Активная таблица проекта · "+t.size+"³";}
            catch(IOException){message="Ошибка чтения. Выберите другую таблицу.";}
            catch(InvalidDataException){message="Файл повреждён. Выберите другую таблицу.";}
        }
        using(var form=new StudioWindow()){
            Studio.Setup(form,"Цветокоррекция",538,304);
            Studio.Text(form,"Цветовая таблица",22,15,495,41,17,Studio.Paper,true);
            Studio.Text(form,"3D LUT для SDR после тональной компрессии. При 0 % исходные цвета сохраняются.",24,57,485,50,10,Studio.Faint);
            var info=Studio.Text(form,message,24,115,295,36,10,Studio.Mint);
            Studio.Action(form,"Импорт .cube",330,115,178,()=>{
                using(var d=new OpenFileDialog{Filter="3D LUT (*.cube)|*.cube"}){
                    if(d.ShowDialog(form)!=DialogResult.OK)return;
                    t=Import(d.FileName);info.Text=t.size+"³ · "+Path.GetFileName(d.FileName);
                }
            });
            Studio.Text(form,"Интенсивность, %",24,173,230,30,10,Studio.Paper);
            var strength=new NumericUpDown{Minimum=0,Maximum=100,Value=t==null?100:t.strength};
            strength.SetBounds(330,176,178,30);form.Controls.Add(strength);
            Studio.Action(form,"Отмена",24,236,138,()=>form.Close());
            Studio.Action(form,"Сохранить LUT",270,236,238,()=>{
                if(t==null)throw new InvalidDataException("Импортируйте таблицу.");
                t.strength=(int)strength.Value;t.Save(file);form.Close();
            },true);
            form.ShowDialog(parent);
        }
    }
}
