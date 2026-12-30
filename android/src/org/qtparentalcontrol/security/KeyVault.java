package org.qtparentalcontrol.security;

import android.security.keystore.KeyGenParameterSpec;
import android.security.keystore.KeyProperties;
import android.util.Base64;
import java.nio.charset.StandardCharsets;
import java.security.KeyStore;
import java.util.Arrays;
import javax.crypto.Cipher;
import javax.crypto.KeyGenerator;
import javax.crypto.SecretKey;
import javax.crypto.spec.GCMParameterSpec;

/** App-local protection of settings only, not part of QPC5. */
public final class KeyVault {
    private KeyVault() {}
    private static final int MAX_PLAIN=131072;
    private static final int HEADER=1+12;
    private static final String PREFIX="org.qtparentalcontrol.vault.v1.";
    private static String alias(String scope) {
        if (!"server".equals(scope) && !"client".equals(scope)) throw new IllegalArgumentException();
        return PREFIX+scope;
    }
    private static SecretKey key(String scope,boolean create) throws Exception {
        final String name=alias(scope);
        KeyStore store=KeyStore.getInstance("AndroidKeyStore");
        store.load(null);
        if (!store.containsAlias(name)) {
            if (!create) throw new IllegalStateException("missing key");
            KeyGenerator generator=KeyGenerator.getInstance(KeyProperties.KEY_ALGORITHM_AES,"AndroidKeyStore");
            generator.init(new KeyGenParameterSpec.Builder(name,KeyProperties.PURPOSE_ENCRYPT|KeyProperties.PURPOSE_DECRYPT)
                .setKeySize(256).setBlockModes(KeyProperties.BLOCK_MODE_GCM)
                .setEncryptionPaddings(KeyProperties.ENCRYPTION_PADDING_NONE)
                .setRandomizedEncryptionRequired(true).build());
            return generator.generateKey();
        }
        java.security.Key found=store.getKey(name,null);
        if (!(found instanceof SecretKey)) throw new IllegalStateException("invalid key");
        return (SecretKey)found;
    }
    public static synchronized String seal(String scope,String base64) {
        byte[] plain=null;
        try {
            if (base64.length()>((MAX_PLAIN+2)/3)*4) return null;
            plain=Base64.decode(base64,Base64.NO_WRAP);
            if (plain.length<1||plain.length>MAX_PLAIN) return null;
            Cipher cipher=Cipher.getInstance("AES/GCM/NoPadding");
            cipher.init(Cipher.ENCRYPT_MODE,key(scope,true));
            cipher.updateAAD(alias(scope).getBytes(StandardCharsets.UTF_8));
            byte[] iv=cipher.getIV();
            if(iv.length!=12)return null;
            byte[] encrypted=cipher.doFinal(plain);
            byte[] blob=new byte[HEADER+encrypted.length];
            blob[0]=1;
            System.arraycopy(iv,0,blob,1,12);
            System.arraycopy(encrypted,0,blob,HEADER,encrypted.length);
            return Base64.encodeToString(blob,Base64.NO_WRAP);
        } catch(Exception e) {return null;}
        finally {if(plain!=null)Arrays.fill(plain,(byte)0);}
    }
    public static synchronized String open(String scope,String base64) {
        byte[] plain=null;
        try {
            if(base64.length()>((MAX_PLAIN+HEADER+16+2)/3)*4)return null;
            byte[] blob=Base64.decode(base64,Base64.NO_WRAP);
            if(blob.length<HEADER+17||blob.length>MAX_PLAIN+HEADER+16||blob[0]!=1)return null;
            Cipher cipher=Cipher.getInstance("AES/GCM/NoPadding");
            // Never generate a new key on decrypt; failure must preserve existing settings.
            cipher.init(Cipher.DECRYPT_MODE,key(scope,false),new GCMParameterSpec(128,blob,1,12));
            cipher.updateAAD(alias(scope).getBytes(StandardCharsets.UTF_8));
            plain=cipher.doFinal(blob,HEADER,blob.length-HEADER);
            if(plain.length<1||plain.length>MAX_PLAIN)return null;
            return Base64.encodeToString(plain,Base64.NO_WRAP);
        } catch(Exception e) {return null;}
        finally {if(plain!=null)Arrays.fill(plain,(byte)0);}
    }
}
