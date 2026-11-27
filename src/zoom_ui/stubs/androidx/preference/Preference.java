package androidx.preference;

import android.content.Context;
import android.view.View;

public class Preference {
    public Preference(Context context) {}
    public void setKey(String key) {}
    public void setOrder(int order) {}
    public void setSelectable(boolean selectable) {}
    public void setPersistent(boolean persistent) {}
    public void setLayoutResource(int layoutResId) {}
    public Context getContext() { return null; }
    public void onBindViewHolder(PreferenceViewHolder holder) {}
}
