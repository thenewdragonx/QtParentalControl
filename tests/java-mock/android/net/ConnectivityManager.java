package android.net;
import java.util.*;
public class ConnectivityManager {
    public Network active;
    public boolean fail=false;
    public final Map<Network,NetworkCapabilities> caps=new LinkedHashMap<>();
    public final Map<Network,LinkProperties> props=new HashMap<>();
    public Network getActiveNetwork(){if(fail)throw new SecurityException();return active;}
    public Network[] getAllNetworks(){return caps.keySet().toArray(new Network[0]);}
    public NetworkCapabilities getNetworkCapabilities(Network n){return caps.get(n);}
    public LinkProperties getLinkProperties(Network n){return props.get(n);}
}
