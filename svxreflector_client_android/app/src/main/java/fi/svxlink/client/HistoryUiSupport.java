package fi.svxlink.client;

import java.text.SimpleDateFormat;
import java.util.Date;
import java.util.Locale;

final class HistoryUiSupport {
    private HistoryUiSupport() {}
    static String formatTurn(String callsign,long timestamp,long durationMillis,String direction){
        String stamp=new SimpleDateFormat("yyyy-MM-dd HH:mm:ss",Locale.ROOT).format(new Date(timestamp));
        return callsign+"\n"+stamp+"  "+HistoryDuration.formatSeconds(durationMillis)+"  "+direction;
    }
    static String formatBytes(long bytes){return String.format(Locale.ROOT,"%.2f MB",bytes/1_000_000.0);}
    static String formatLatestTime(long timestamp){
        return timestamp <= 0 ? "--:--:--" : new SimpleDateFormat("HH:mm:ss", Locale.ROOT).format(new Date(timestamp));
    }
}
