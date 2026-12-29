package com.khel.app.library

import android.annotation.SuppressLint
import android.view.LayoutInflater
import android.view.View
import android.view.ViewGroup
import android.widget.ImageView
import android.widget.TextView
import androidx.leanback.widget.BaseGridView
import androidx.leanback.widget.HorizontalGridView
import androidx.recyclerview.widget.RecyclerView
import com.khel.app.R
import com.khel.app.data.Game
import java.io.File

/** The shelves below each other, each with its games side by side. */
class ShelfAdapter(
    private val pictures: PictureLoader,
    private val onFocused: (Game) -> Unit,
    private val onChosen: (Game) -> Unit,
) : RecyclerView.Adapter<ShelfAdapter.ShelfHolder>() {

    var shelves: List<Shelf> = emptyList()
        private set

    /** How far along each shelf you were, by its title. A shelf scrolled off the screen is reused. */
    private val places = HashMap<String, Int>()
    private val sparePictures = RecyclerView.RecycledViewPool().apply { setMaxRecycledViews(0, SPARE_CARDS) }

    @SuppressLint("NotifyDataSetChanged")  // everything can be different
    fun show(shelves: List<Shelf>, keepPlaces: Boolean) {
        if (!keepPlaces) places.clear()
        if (shelves == this.shelves) return
        this.shelves = shelves
        notifyDataSetChanged()
    }

    override fun getItemCount() = shelves.size

    override fun onCreateViewHolder(parent: ViewGroup, viewType: Int) =
        ShelfHolder(LayoutInflater.from(parent.context).inflate(R.layout.shelf, parent, false))

    override fun onBindViewHolder(holder: ShelfHolder, position: Int) = holder.bind(shelves[position])

    inner class ShelfHolder(view: View) : RecyclerView.ViewHolder(view) {
        private val title: TextView = view.findViewById(R.id.shelfTitle)
        private val cards: HorizontalGridView = view.findViewById(R.id.cards)
        private val adapter = CardAdapter()

        init {
            cards.setRecycledViewPool(sparePictures)
            cards.alignAtStart(cards.paddingStart)
            cards.adapter = adapter
        }

        fun bind(shelf: Shelf) {
            title.text = shelf.title
            adapter.show(shelf)
            cards.selectedPosition = (places[shelf.title] ?: 0).coerceAtMost(shelf.games.size - 1)
        }
    }

    private inner class CardAdapter : RecyclerView.Adapter<CardHolder>() {
        private var shelf = Shelf("", emptyList())

        @SuppressLint("NotifyDataSetChanged")
        fun show(shelf: Shelf) {
            if (shelf == this.shelf) return
            this.shelf = shelf
            notifyDataSetChanged()
        }

        override fun getItemCount() = shelf.games.size

        override fun onCreateViewHolder(parent: ViewGroup, viewType: Int) =
            CardHolder(LayoutInflater.from(parent.context).inflate(R.layout.card, parent, false))

        override fun onBindViewHolder(holder: CardHolder, position: Int) {
            val game = shelf.games[position]
            holder.title.text = game.title
            holder.title.visibility = View.VISIBLE
            pictures.show(holder.picture, game.coverPath?.let(::File), holder.itemView.layoutParams.width) {
                holder.title.visibility = View.GONE
            }
            holder.itemView.setOnClickListener { onChosen(game) }
            holder.itemView.setOnFocusChangeListener { card, focused ->
                val size = if (focused) FOCUSED_SIZE else 1f
                card.animate().scaleX(size).scaleY(size).setDuration(GROW_MS)
                if (focused) {
                    places[shelf.title] = holder.bindingAdapterPosition.coerceAtLeast(0)
                    onFocused(game)
                }
            }
        }
    }

    private class CardHolder(view: View) : RecyclerView.ViewHolder(view) {
        val title: TextView = view.findViewById(R.id.cardTitle)
        val picture: ImageView = view.findViewById(R.id.cardPicture)
    }

    private companion object {
        const val SPARE_CARDS = 24
        const val FOCUSED_SIZE = 1.1f
        const val GROW_MS = 120L
    }
}

/** What you are on stays in one place, [offsetPx] from the start; the rest moves past it. */
fun BaseGridView.alignAtStart(offsetPx: Int) {
    windowAlignment = BaseGridView.WINDOW_ALIGN_LOW_EDGE
    windowAlignmentOffset = offsetPx
    windowAlignmentOffsetPercent = BaseGridView.WINDOW_ALIGN_OFFSET_PERCENT_DISABLED
    itemAlignmentOffset = 0
    itemAlignmentOffsetPercent = BaseGridView.ITEM_ALIGN_OFFSET_PERCENT_DISABLED
}
