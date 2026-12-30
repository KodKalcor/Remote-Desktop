import java.awt.image.BufferedImage;
import java.io.File;
import javax.imageio.ImageIO;

/** Locate the three strokes of the menu button in an emulator screenshot.
 * Status-bar height can change between images of the same Android release. */
public class AndroidLayout {
    public static void main(String[] args) throws Exception {
        BufferedImage screen=ImageIO.read(new File(args[0]));
        int width=screen.getWidth(),height=screen.getHeight();
        if(width>=height)throw new IllegalStateException("Expected a portrait phone");
        double scale=width/400.0;
        int inset=-1,lines=0;
        boolean inside=false;
        for(int y=0;y<height/4;y++){
            boolean dark=true;
            for(int x=(int)(21*scale);x<(int)(37*scale);x++){
                int rgb=screen.getRGB(x,y);
                if(((rgb>>16)&255)>55||((rgb>>8)&255)>78||(rgb&255)>110){
                    dark=false;
                    break;
                }
            }
            if(dark&&!inside){
                if(lines++==0)inset=y-(int)Math.round(24*scale);
                if(lines==3){
                    if(inset<7*scale||Math.abs(y-inset-38*scale)>2)break;
                    System.out.println(width+" "+inset);
                    return;
                }
            }
            inside=dark;
        }
        throw new IllegalStateException("Menu not found inside the phone safe area");
    }
}
