import com.tim.nuspacker.Settings;
import com.tim.nuspacker.nuspackage.crypto.Key;
import com.tim.nuspacker.nuspackage.packaging.ContentRules;
import com.tim.nuspacker.nuspackage.packaging.NUSPackageFactory;
import com.tim.nuspacker.nuspackage.packaging.NusPackageConfiguration;
import com.tim.nuspacker.utils.XMLParser;
import java.io.File;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.HexFormat;
import java.security.SecureRandom;

// The common key is passed in memory, never in command-line arguments.
public class Pack {
    public static void main(String[] args) throws Exception {
        byte[] common = System.in.readNBytes(16);
        if (common.length != 16) throw new IllegalArgumentException();
        byte[] title = System.in.readNBytes(16);
        if (title.length == 0) {
            title = new byte[16];
            new SecureRandom().nextBytes(title);
        } else if (title.length != 16) {
            throw new IllegalArgumentException();
        }
        var hex = HexFormat.of();
        Files.createDirectories(Path.of(Settings.tmpDir));
        Files.createDirectories(Path.of(args[1]));
        var parser = new XMLParser();
        parser.loadDocument(new File(args[0], "code/app.xml"));
        var app = parser.getAppXMLInfo();
        var rules = ContentRules.getCommonRules(app.getGroupID(), app.getTitleID());
        // Append the new movie instead of changing the meaning of v1 slots 5-7.
        java.util.List<?> list = rules.getRules();
        for (int i = 0; i < list.size(); i++) {
            var rule = (com.tim.nuspacker.nuspackage.interfaces.IContentRule) list.get(i);
            if (rule.getPattern().equals("/meta/bootMovie.h264")) {
                java.util.Collections.rotate(list.subList(i, list.size()), -1);
                break;
            }
        }
        var config = new NusPackageConfiguration(args[0], app, new Key(hex.formatHex(title)),
                                                new Key(hex.formatHex(common)), rules);
        NUSPackageFactory.createNewPackage(config).packContents(args[1]);
    }
}
