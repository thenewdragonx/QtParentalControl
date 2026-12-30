package android.net;
import java.util.*;
public class LinkProperties {
    private final List<LinkAddress> addresses;
    public LinkProperties(LinkAddress... ips){addresses=Arrays.asList(ips);}
    public List<LinkAddress> getLinkAddresses(){return addresses;}
}
