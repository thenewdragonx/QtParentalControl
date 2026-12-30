package android.net;
import java.net.*;
public class LinkAddress {
    private final InetAddress ip;
    public LinkAddress(String host)throws UnknownHostException{ip=InetAddress.getByName(host);}
    public InetAddress getAddress(){return ip;}
}
