package fi.svxlink.client;

import java.io.ByteArrayOutputStream;
import java.io.Closeable;
import java.io.EOFException;
import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.io.RandomAccessFile;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.Arrays;

/** Minimal bounded Ogg Opus page writer and packet reader; no codec or Android dependency. */
final class HistoryOggOpus {
    private static final int SERIAL = 0x53565848;
    private HistoryOggOpus() {}

    static long verifiedEosSamples(File file) throws IOException {
        if (file == null || !file.isFile()) throw new IOException("History recording is missing");
        try (RandomAccessFile input = new RandomAccessFile(file, "r")) {
            if (input.length() < 27) throw new IOException("History recording has no complete Ogg EOS page");
            byte[] page = new byte[27];
            input.seek(input.length() - page.length);
            input.readFully(page);
            if (page[0] != 'O' || page[1] != 'g' || page[2] != 'g' || page[3] != 'S' ||
                    page[4] != 0 || (page[5] & 255) != 4 || page[26] != 0) {
                throw new IOException("Invalid Ogg EOS page");
            }
            int expected = get32(page, 22);
            put32(page, 22, 0);
            if (crc(page) != expected) throw new IOException("Ogg EOS CRC mismatch");
            long samples = get64(page, 6);
            if (samples <= 0) throw new IOException("Invalid Ogg EOS granule position");
            return samples;
        }
    }

    static final class Writer implements Closeable {
        private final OutputStream out;
        private final int serial;
        private int sequence;
        private long granule;
        private boolean closed;
        Writer(OutputStream out, long timestampMillis, String vendor) throws IOException {
            this.out=out; serial=(int)(timestampMillis^(timestampMillis>>>32)^SERIAL);
            byte[] head=new byte[19]; System.arraycopy(ascii("OpusHead"),0,head,0,8); head[8]=1;head[9]=1;put16(head,10,0);put32(head,12,48000);page(head,0,2);
            byte[] v=vendor.getBytes(StandardCharsets.UTF_8), tags=new byte[16+v.length];System.arraycopy(ascii("OpusTags"),0,tags,0,8);put32(tags,8,v.length);System.arraycopy(v,0,tags,12,v.length);put32(tags,12+v.length,0);page(tags,0,0);
        }
        synchronized void packet(byte[] data,int length,int samples)throws IOException {if(closed)throw new IOException("Ogg stream closed");if(data==null||length<1||length>data.length||length>4000||samples<1||samples>5760)throw new IOException("Invalid Opus packet");granule+=samples;page(Arrays.copyOf(data,length),granule,0);}
        private void page(byte[] packet,long gp,int flags)throws IOException {int n=packet.length,segments=n==0?0:n/255+1;if(segments>255)throw new IOException("Ogg packet too large");byte[] p=new byte[27+segments+n];System.arraycopy(ascii("OggS"),0,p,0,4);p[4]=0;p[5]=(byte)flags;put64(p,6,gp);put32(p,14,serial);put32(p,18,sequence++);p[26]=(byte)segments;int rem=n;for(int i=0;i<segments;i++){int l=Math.min(255,rem);p[27+i]=(byte)l;rem-=l;}System.arraycopy(packet,0,p,27+segments,n);put32(p,22,crc(p));out.write(p);}
        @Override public synchronized void close()throws IOException {if(!closed){page(new byte[0],granule,4);out.flush();closed=true;}}
    }

    static final class Reader implements Closeable {
        private final InputStream in; private final ArrayList<byte[]> pending=new ArrayList<byte[]>();
        private int pendingIndex,serial,sequence,headerCount; private boolean started,eos; private ByteArrayOutputStream continuation;
        Reader(InputStream in){this.in=in;}
        byte[] nextPacket()throws IOException {
            while(true){if(pendingIndex<pending.size())return pending.get(pendingIndex++);if(eos)return null;
                byte[] fixed=readN(27,true);if(fixed==null)throw new EOFException("Ogg stream ended before EOS");
                if(fixed[0]!='O'||fixed[1]!='g'||fixed[2]!='g'||fixed[3]!='S'||fixed[4]!=0)throw new IOException("Invalid Ogg page");
                int flags=fixed[5]&255;if((flags&~7)!=0)throw new IOException("Invalid Ogg page flags");int count=fixed[26]&255;byte[] lace=readN(count,false);int size=0;for(byte b:lace){size+=b&255;if(size>65025)throw new IOException("Ogg page too large");}
                byte[] body=readN(size,false),full=new byte[27+count+size];System.arraycopy(fixed,0,full,0,27);System.arraycopy(lace,0,full,27,count);System.arraycopy(body,0,full,27+count,size);int expected=get32(full,22);put32(full,22,0);if(crc(full)!=expected)throw new IOException("Ogg CRC mismatch");
                int ps=get32(fixed,14),sq=get32(fixed,18);boolean bos=(flags&2)!=0;
                if(!started){if(!bos||(flags&1)!=0||sq!=0)throw new IOException("Invalid Ogg BOS page");serial=ps;sequence=0;started=true;}else if(bos)throw new IOException("Repeated Ogg BOS");
                if(ps!=serial||sq!=sequence++)throw new IOException("Ogg serial or sequence mismatch");
                boolean continued=(flags&1)!=0;if(continued!=(continuation!=null))throw new IOException("Invalid Ogg continuation flag");
                pending.clear();pendingIndex=0;int p=0,start=0;
                for(int i=0;i<count;i++){int l=lace[i]&255;p+=l;if((continuation==null?0:continuation.size())+p-start>4000)throw new IOException("Opus packet too large");if(l<255){if(continuation!=null){continuation.write(body,start,p-start);pending.add(continuation.toByteArray());continuation=null;}else if(p>start)pending.add(Arrays.copyOfRange(body,start,p));start=p;}}
                if(start<size){if(continuation==null)continuation=new ByteArrayOutputStream();continuation.write(body,start,size-start);if(continuation.size()>4000)throw new IOException("Opus packet too large");}
                for(byte[] packet:pending)validateHeader(packet);
                if((flags&4)!=0){if(continuation!=null)throw new IOException("EOS with incomplete packet");if(headerCount<2)throw new IOException("EOS before Opus headers");eos=true;}
            }
        }
        private void validateHeader(byte[] b)throws IOException {
            if(headerCount==0){if(b.length!=19||!prefix(b,"OpusHead")||(b[8]&255)!=1||(b[9]&255)!=1||get16(b,10)!=0||(b[18]&255)!=0)throw new IOException("Invalid OpusHead");headerCount++;}
            else if(headerCount==1){if(!prefix(b,"OpusTags")||b.length<16)throw new IOException("Invalid OpusTags");long vendor=u32(b,8);if(vendor>b.length-16L)throw new IOException("Invalid OpusTags vendor length");int p=12+(int)vendor;long comments=u32(b,p);p+=4;if(comments>(b.length-p)/4)throw new IOException("Invalid OpusTags comment count");for(int i=0;i<(int)comments;i++){long n=u32(b,p);p+=4;if(n>b.length-p)throw new IOException("Invalid OpusTags comment length");p+=(int)n;}headerCount++;}
            else if(prefix(b,"OpusHead")||prefix(b,"OpusTags"))throw new IOException("Unexpected Opus header packet");
        }
        private byte[] readN(int n,boolean allowEof)throws IOException {byte[] b=new byte[n];int p=0;while(p<n){int r=in.read(b,p,n-p);if(r<0){if(p==0&&allowEof)return null;throw new EOFException("Truncated Ogg page");}if(r==0)continue;p+=r;}return b;}
        @Override public void close()throws IOException{in.close();}
    }
    private static byte[] ascii(String s){return s.getBytes(StandardCharsets.US_ASCII);} private static boolean prefix(byte[]b,String s){byte[] x=ascii(s);if(b.length<x.length)return false;for(int i=0;i<x.length;i++)if(b[i]!=x[i])return false;return true;}
    private static int crc(byte[]b){int c=0;for(byte x:b){c^=(x&255)<<24;for(int i=0;i<8;i++)c=(c&0x80000000)!=0?(c<<1)^0x04c11db7:c<<1;}return c;}
    private static long u32(byte[]b,int p){return get32(b,p)&0xffffffffL;}private static void put16(byte[]b,int p,int x){b[p]=(byte)x;b[p+1]=(byte)(x>>>8);}private static int get16(byte[]b,int p){return(b[p]&255)|((b[p+1]&255)<<8);}private static void put32(byte[]b,int p,int x){for(int i=0;i<4;i++)b[p+i]=(byte)(x>>>(8*i));}private static int get32(byte[]b,int p){return(b[p]&255)|((b[p+1]&255)<<8)|((b[p+2]&255)<<16)|(b[p+3]<<24);}private static void put64(byte[]b,int p,long x){for(int i=0;i<8;i++)b[p+i]=(byte)(x>>>(8*i));}private static long get64(byte[]b,int p){long x=0;for(int i=0;i<8;i++)x|=(b[p+i]&255L)<<(8*i);return x;}
}
