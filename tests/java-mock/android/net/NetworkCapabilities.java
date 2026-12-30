package android.net;
import java.util.*;
public class NetworkCapabilities {
    public static final int TRANSPORT_CELLULAR=0,TRANSPORT_WIFI=1,TRANSPORT_ETHERNET=3,TRANSPORT_VPN=4;
    private final Set<Integer> transports=new HashSet<>();
    public NetworkCapabilities(int... values){for(int v:values)transports.add(v);}
    public boolean hasTransport(int t){return transports.contains(t);}
}
